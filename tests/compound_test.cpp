#include "master.h"
#include "archive/archive_pack.h"
#include "worker/worker.h"
#include "worker/worker_main.h"
#include "worker/job_io.h"
#include "worker/tools/python_tools.h"
#include "worker/tools/marshal.h"
#include "ipc/protocol.h"
#include <npk/archive.hpp>
#include <npk/decoder.hpp>
#include <npk/encoder.hpp>
#include <Python.h>
#include <marshal.h>
#include <code.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <span>
#include <utility>
using namespace nxscriptpp;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Buffer bytes(const std::string& s) { return {s.begin(), s.end()}; }
Buffer read(const fs::path& p) { std::ifstream f(p, std::ios::binary); require(bool(f), "reading fixture"); return {std::istreambuf_iterator<char>(f), {}}; }
void write(const fs::path& p, const Buffer& data) { fs::create_directories(p.parent_path()); std::ofstream f(p, std::ios::binary); f.write(reinterpret_cast<const char*>(data.data()), data.size()); require(bool(f), "writing fixture"); }
std::vector<ipc::ResultWire> run(Operation op, const fs::path& in, const fs::path& out,
                               bool overwrite = false, std::optional<fs::path> path = {}) {
    Options options; options.operation = op; options.input = in; options.output = out;
    options.overwrite = overwrite; options.script_path = std::move(path);
    Master master(options, 2); master.init_workers(2); master.run();
    const auto& stats=master.get_statistics();
    const auto& counts=stats.get_counts();
    require(counts.completed==master.get_results().size() && counts.completed==counts.good+counts.failed+counts.skipped,
            "process result/statistics totals differ");
    auto grouped=stats.get_root().completed+stats.get_unresolved_failures();
    for(const auto& [folder,count]:stats.get_folders()) grouped+=count.completed;
    require(grouped==counts.completed && stats.get_errors().size()==counts.failed,"lost folder/error statistics");
    require(counts.skipped==std::count_if(master.get_results().begin(),master.get_results().end(),
        [](const auto& r){return r.skipped;}),"skip counted as new output");
    return master.get_results();
}

#ifdef _WIN32
void check_large_worker_compile(const fs::path& root) {
    // Consecutive branches create a long basic-block path in the CPython compiler.
    std::string source = "def choose(check):\n";
    for (int i = 0; i < 16000; ++i)
        source += "    if check():\n        return 1\n";
    source += "    return 0\n";
    const auto input = root / "large.py";
    const auto output = root / "compiled";
    write(input, bytes(source));

    const auto results = run(Operation::compile, input, output);
    require(results.size() == 1 && !results.front().failure &&
            fs::is_regular_file(output / "large.pyc"), "large function did not compile in the worker");
}
#endif

// A constant bool is deliberately different from a Python 2 name lookup of True.
// Both decompilers render compilable source; both must fail native verification.
Buffer bool_constant(const Buffer& pyc) {
    auto* original = PyMarshal_ReadObjectFromString(reinterpret_cast<char*>(const_cast<std::uint8_t*>(pyc.data()+8)), pyc.size()-8);
    require(original && PyCode_Check(original), "loading bool fixture");
    auto* c = reinterpret_cast<PyCodeObject*>(original);
    auto* constants = PyTuple_New(PyTuple_GET_SIZE(c->co_consts));
    require(constants, "allocating bool fixture");
    for (Py_ssize_t i=0; i<PyTuple_GET_SIZE(constants); ++i) {
        auto* value = PyTuple_GET_ITEM(c->co_consts,i);
        if (PyInt_Check(value) && PyInt_AS_LONG(value)==1) value=Py_True;
        Py_INCREF(value); PyTuple_SET_ITEM(constants,i,value);
    }
    auto* changed = PyCode_New(c->co_argcount,c->co_nlocals,c->co_stacksize,c->co_flags,
        c->co_code,constants,c->co_names,c->co_varnames,c->co_freevars,c->co_cellvars,
        c->co_filename,c->co_name,c->co_firstlineno,c->co_lnotab);
    Py_DECREF(constants); require(changed, "constructing bool fixture");
    auto* payload = PyMarshal_WriteObjectToString(reinterpret_cast<PyObject*>(changed),2);
    require(payload, "serializing bool fixture");
    Buffer result(pyc.begin(),pyc.begin()+8);
    const auto* start = reinterpret_cast<std::uint8_t*>(PyString_AS_STRING(payload));
    result.insert(result.end(),start,start+PyString_GET_SIZE(payload));
    Py_DECREF(payload); Py_DECREF(changed); Py_DECREF(original); return result;
}
void codec() {
    ipc::JobWire job{19,Operation::unpack,"in/item.nxs","in","out",false,{},true,
                     "out/_failed_1","out/_unverified_2",ProcessingStage::uncompyle6,1024};
    auto frame=ipc::encode_job_frame(job);auto j=ipc::decode_job(std::span(frame).subspan(4));
    require(j.stop_before==job.stop_before && j.failed_root==job.failed_root && j.unverified_root==job.unverified_root,"job IPC lost recovery roots");
    require(j.archive_payload_size == job.archive_payload_size,"job IPC lost the archive payload size");
    ipc::ResultWire result{19,ipc::Failure{ipc::FailureStage::processing,"rejected",ProcessingStage::verify_uncompyle6,FailureKind::unverified},42,"pkg/item.py","_unverified_2/pkg/item.py",false};
    frame=ipc::encode_result_frame(result);auto r=ipc::decode_result(std::span(frame).subspan(4));
    require(r.output_path==result.output_path && r.artifact_path==result.artifact_path && r.failure->kind==FailureKind::unverified && r.failure->processing_stage==ProcessingStage::verify_uncompyle6 && r.duration_us==42,"result IPC lost artifact metadata");
    result.failure.reset();
    result.decompilation = Decompilation{Decompiler::uncompyle6, VerificationStage::control_flow};
    frame = ipc::encode_result_frame(result);
    r = ipc::decode_result(std::span(frame).subspan(4));
    require(r.decompilation && r.decompilation->backend == Decompiler::uncompyle6 &&
            r.decompilation->tier == VerificationStage::control_flow, "result IPC lost decompilation metadata");
    frame=ipc::encode_progress_frame({19,ProcessingStage::deobfuscate,"pkg/item.py"});
    auto progress=ipc::decode_progress(std::span(frame).subspan(4));
    require(progress.output_path=="pkg/item.py" && progress.stage==ProcessingStage::deobfuscate,"progress IPC lost path");
}

void write_archive(const fs::path& path, const std::vector<std::pair<std::uint32_t, Buffer>>& scripts)
{
    Buffer archive{'N', 'X', 'P', 'K'};
    archive.resize(24);
    const auto put = [&](std::size_t offset, std::uint32_t value) {
        for (unsigned byte = 0; byte < 4; ++byte)
            archive[offset + byte] = static_cast<std::uint8_t>(value >> (8 * byte));
    };
    std::vector<npk::Entry> entries;
    for (const auto& [id, payload] : scripts) {
        const auto raw = std::as_bytes(std::span(payload));
        const auto flags = npk::Entry::kEncryptedFlag | static_cast<unsigned>(npk::Compression::lz4);
        const auto stored = npk::encode(raw, flags);
        require(stored.has_value(), "creating archive fixture");
        entries.push_back(npk::make_entry(id, static_cast<std::uint32_t>(archive.size()), raw, *stored, flags));
        for (const auto byte : *stored) archive.push_back(std::to_integer<std::uint8_t>(byte));
    }
    put(4, static_cast<std::uint32_t>(entries.size()));
    put(20, static_cast<std::uint32_t>(archive.size()));
    for (const auto& entry : entries) {
        for (const auto field : {entry.id, entry.offset, entry.packed_size, entry.raw_size,
                                 entry.crc_packed, entry.crc_raw, entry.flags}) {
            const auto offset = archive.size();
            archive.resize(offset + 4);
            put(offset, field);
        }
    }
    write(path, archive);
}

void check_archive_unpack(Worker& worker, const fs::path& root)
{
    const auto install = root / "game";
    fs::create_directories(install / "neox_bin");
    const auto base = worker.pack(bytes("value = 1\n"), "ui/item.py");
    const auto patch = worker.pack(bytes("value = 2\n"), "ui/item.py");
    const auto loose = worker.pack(bytes("value = 3\n"), "ignored.py");
    require(!base.error && !patch.error && !loose.error, "creating script fixtures");
    const auto base_archive = install / "script.npk";
    const auto patch_archive = install / "Documents/script_patch.npk";
    write_archive(base_archive, {{1, base.data}});
    // Entry payloads can exceed the metadata frame limit.
    write_archive(patch_archive, {{1, patch.data}, {2, Buffer(ipc::max_message_size + 1, 'x')}});
    write_archive(install / "Documents/res.npk", {{3, loose.data}});
    write(install / "Documents/loose.nxs", loose.data);

    Options options;
    options.operation = Operation::unpack;
    options.install = install;
    options.output = root / "installed-scripts";
    const auto output = fs::path("ui/item.py");
    const auto check_results = [&] {
        Master master(options, 2);
        require(std::ranges::all_of(master.get_jobs(), [](const auto& job) {
            return job.path.extension() == ".nxs";
        }), "archive entry labels use the wrong script extension");
        master.init_workers(2);
        master.run();
        const auto& results = master.get_results();
        require(results.size() == 2, "unexpected archive selection or duplicate entries");
        require(std::ranges::none_of(results, [](const auto& result) { return result.failure.has_value(); }),
                "archive worker failed");
        require(master.get_statistics().get_counts().skipped == 1, "non-script entry was not skipped");
        require(read(options.output / output) == bytes("value = 2\n"), "mount priority or output path changed");
        require(!fs::exists(options.output / "ignored.py"), "installation processed an unrelated input");
    };
    check_results();
    options.install.reset();
    options.input = base_archive;
    options.additional_inputs = {patch_archive};
    options.output = root / "explicit-archives";
    check_results();
}

void check_archive_pack(Worker& worker, const fs::path& root)
{
    const auto archive_path = root / "scripts.npk";
    const auto id_one = script_archive_id("lib/one.py");
    const auto id_two = script_archive_id("ui/two.py");
    const auto original_one = worker.pack(bytes("value = 1\n"), "lib/one.py");
    const auto original_two = worker.pack(bytes("value = 2\n"), "ui/two.py");
    require(!original_one.error && !original_two.error, "creating archive replacement fixtures");
    write_archive(archive_path, {{id_one, original_one.data}, {id_two, original_two.data},
                                 {42, bytes("resource to preserve")}});
    const auto original_archive = read(archive_path);

    Options options;
    options.operation = Operation::pack;
    options.input = root / "outside/one.py";
    options.additional_inputs = {root / "outside/ui/two.py"};
    options.output = archive_path;
    write(options.input, bytes("value = 100\n"));
    write(options.additional_inputs.front(), bytes("this is invalid Python !\n"));
    bool rejected = false;
    try {
        pack_into_archive(options, 2);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected && read(archive_path) == original_archive, "compile failure modified the archive");

    write(options.additional_inputs.front(), bytes("value = 200\n"));
    require(pack_into_archive(options, 2) == 0, "archive pack failed");
    auto archive = npk::Archive::open(archive_path);
    require(archive.has_value() && archive->entries().size() == 3, "archive pack changed the entry list");
    npk::Decoder decoder;
    const auto decode = [&](std::uint32_t id) {
        const auto* entry = archive->find(id);
        require(entry && entry->encrypted() && entry->compression() == npk::Compression::lz4,
                "archive pack changed codec flags");
        auto raw = decoder.read(*archive, *entry);
        require(raw.has_value(), "reading the replaced entry");
        Buffer result;
        for (auto byte : *raw) result.push_back(std::to_integer<std::uint8_t>(byte));
        return result;
    };
    const auto one = worker.unpack(decode(id_one));
    const auto two = worker.unpack(decode(id_two));
    require(!one.error && one.path == fs::path("lib/one.py") && one.data == bytes("value = 100\n"),
            "archive pack lost the original embedded path");
    require(!two.error && two.path == fs::path("ui/two.py") && two.data == bytes("value = 200\n"),
            "archive pack did not replace a nested script");
    require(decode(42) == bytes("resource to preserve"), "archive pack touched an unrelated resource");

    auto updated = read(archive_path);
    options.additional_inputs = {root / "outside/missing.py"};
    write(options.additional_inputs.front(), bytes("value = 300\n"));
    rejected = false;
    try {
        pack_into_archive(options, 2);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected && read(archive_path) == updated, "unmatched input modified the archive");
}

void check(const fs::path& root) {
    codec();
#ifdef _WIN32
    check_large_worker_compile(root);
#endif
    Worker worker;
    check_archive_unpack(worker, root);
    check_archive_pack(worker, root);
    const auto source=bytes("value = 1\n");
    auto compiled=worker.compile(source,"pkg/item.py"); require(!compiled.error,"fixture compilation");
    PythonTools python;
    const auto matches=[&](const Buffer& pyc,const Buffer& text) {return bool(python.verify(std::span(pyc).subspan(8),text));};
    auto packed=worker.pack(source,"pkg/item.py");require(!packed.error,"direct pack");
    auto unpacked=worker.unpack(packed.data,"archive");
    require(!unpacked.error && unpacked.path==fs::path("archive/pkg/item.py") && matches(compiled.data,unpacked.data),"direct unpack path/logic");
    auto forced=worker.unpack(packed.data,{},true);require(!forced.error && matches(compiled.data,forced.data),"forced fallback unpack");
    require(unpacked.decompilation && unpacked.decompilation->backend == Decompiler::pycdc &&
            unpacked.decompilation->tier == VerificationStage::exact, "unpack lost the accepted pycdc tier");
    require(forced.decompilation && forced.decompilation->backend == Decompiler::uncompyle6,
            "unpack lost the accepted fallback decompiler");

    const auto audio_source = bytes(
        "from __future__ import absolute_import, print_function\n"
        "def read_audio_base64(path):\n"
        "    with open(six.text_type(path, 'utf-8') if isinstance(path, six.binary_type) else path, 'rb') as f:\n"
        "        audio_b64 = six.ensure_text(base64.b64encode(f.read()), 'utf-8')\n"
        "    return audio_b64\n");
    const auto audio = worker.compile(audio_source, "module/ugc/UgcManager.py");
    const auto malformed_audio = [&] {
        marshal::MarshalCode fixture(std::span(audio.data).subspan(8));
        const auto field = fixture.get_codes().front().instructions;
        Buffer instructions(field.value.begin(), field.value.end());
        require(instructions.size() == 97 && instructions[36] == 110 && instructions[37] == 3,
                "audio fixture lacks the expected ternary jump");
        instructions[37] = 0;
        const auto payload = fixture.replace_strings({{field, std::move(instructions)}});
        Buffer pyc(audio.data.begin(), audio.data.begin() + 8);
        pyc.insert(pyc.end(), payload.begin(), payload.end());
        return pyc;
    }();
    require(!matches(malformed_audio, audio_source), "verifier accepted the malformed input as equivalent");
    const auto has_repair_note = [](const Buffer& source) {
        return std::string(source.begin(), source.end()).find("repaired a malformed branch") != std::string::npos;
    };
    auto repaired = worker.decompile(malformed_audio);
    require(!repaired.error && has_repair_note(repaired.data) && matches(audio.data, repaired.data),
            "standalone decompile failed to repair the known audio branch");
    auto clean_audio = worker.decompile(audio.data);
    require(!clean_audio.error && !has_repair_note(clean_audio.data), "repair marked already-valid input");
    auto audio_obfuscated = worker.obfuscate(malformed_audio);
    require(!audio_obfuscated.error, "obfuscating malformed audio fixture");
    auto audio_restored = worker.deobfuscate(audio_obfuscated.data);
    require(!audio_restored.error && audio_restored.data == malformed_audio, "raw bytecode round trip applied the repair");
    auto audio_encrypted = worker.encrypt(audio_obfuscated.data, "module/ugc/UgcManager.py");
    require(!audio_encrypted.error, "encrypting malformed audio fixture");
    repaired = worker.unpack(audio_encrypted.data);
    require(!repaired.error && has_repair_note(repaired.data) && matches(audio.data, repaired.data),
            "unpack failed to repair the known audio branch");

    auto stopped=worker.pack(source,"pkg/item.py",{}, {},ProcessingStage::obfuscate);
    require(stopped.error && stopped.artifact==ArtifactKind::intermediate && matches(stopped.data,source),"compile checkpoint recovery");
    auto badpath=worker.pack(source,"pkg/item.py",fs::path("../escape.py"));
    require(badpath.error && badpath.stage==ProcessingStage::encrypt && badpath.artifact==ArtifactKind::intermediate,"pack encryption failure checkpoint");
    auto stock=worker.deobfuscate(badpath.data);require(!stock.error && matches(stock.data,source),"last good pack artifact is obfuscated pyc");
    auto syntax=worker.pack(bytes("def invalid(\n"),"bad.py");require(syntax.error && syntax.artifact==ArtifactKind::none,"first-stage failure must have no artifact");

    write(root/"src/pkg/item.py",source);
    auto results=run(Operation::pack,root/"src",root/"packed");
    require(results.size()==1 && !results[0].failure && results[0].output_path.extension()==".nxs","process pack");
    const auto packed_file = root/"packed"/results[0].output_path;
    const auto encrypted_tree = root/"encrypted";
    write(encrypted_tree/"archive/item.NXS", read(packed_file));
    write(encrypted_tree/"legacy.enc", bytes("should be ignored"));
    results=run(Operation::unpack,encrypted_tree,root/"unpacked");
    require(results.size()==1 && !results[0].failure && results[0].output_path==fs::path("archive/pkg/item.py"),"process unpack tree");
    require(matches(compiled.data,read(root/"unpacked"/results[0].output_path)),"process unpack source verification");
    results=run(Operation::unpack,encrypted_tree,root/"unpacked");require(results[0].skipped,"skip not reported");
    results=run(Operation::unpack,encrypted_tree,root/"unpacked",true);require(!results[0].skipped && !results[0].failure,"overwrite failed");
    results = run(Operation::decrypt, encrypted_tree/"archive/item.NXS", root/"decrypted");
    require(results.size() == 1 && !results[0].failure && results[0].output_path == fs::path("pkg/item.pyc"),
            "standalone decrypt did not accept a case-insensitive .nxs input");
    results = run(Operation::encrypt, root/"decrypted", root/"reencrypted");
    require(results.size() == 1 && !results[0].failure &&
            results[0].output_path == packed_file.filename(), "standalone encrypt used the wrong output name");
    results=run(Operation::pack,root/"src/pkg/item.py",root/"override",false,fs::path("other/name.py"));
    auto decoded=worker.decrypt(read(root/"override"/results[0].output_path));
    require(!decoded.error && decoded.path==fs::path("other/name.pyc"),"single-file path override");
    results=run(Operation::pack,root/"src/pkg/item.py",root/"pack-failed",false,fs::path("../escape.py"));
    require(results[0].failure && results[0].failure->processing_stage==ProcessingStage::encrypt &&
            results[0].artifact_path==fs::path("_failed/item.pyc"),"pack intermediate publication");
    auto pack_checkpoint=worker.deobfuscate(read(root/"pack-failed"/results[0].artifact_path));
    require(!pack_checkpoint.error && matches(pack_checkpoint.data,source),"published pack checkpoint is incomplete");

    // Encrypt a valid marshal object with an undefined encoded opcode.
    marshal::MarshalCode module(std::span(compiled.data).subspan(8));
    auto payload=module.replace_strings({{module.get_codes().back().instructions,Buffer{255,0,0}}});
    Buffer broken(compiled.data.begin(),compiled.data.begin()+8);broken.insert(broken.end(),payload.begin(),payload.end());
    auto encrypted=worker.encrypt(broken,"qa/broken.py");require(!encrypted.error,"bad-opcode fixture encryption");
    write(root/"bad-in/broken.nxs",encrypted.data);
    write(root/"bad-out/_failed/preserve.txt",bytes("old"));
    results=run(Operation::unpack,root/"bad-in",root/"bad-out");
    require(results[0].failure && results[0].failure->kind==FailureKind::failed && results[0].failure->processing_stage==ProcessingStage::deobfuscate,"tool failure classification");
    require(results[0].artifact_path==fs::path("_failed_1/qa/broken.pyc"),"failed counter/path");
    auto decrypted=worker.decrypt(encrypted.data);
    require(read(root/"bad-out"/results[0].artifact_path)==decrypted.data,"failed artifact isn't last good stage");
    require(read(root/"bad-out/_failed/preserve.txt")==bytes("old"),"old failure tree overwritten");
    write(root/"bad-in/duplicate.nxs",encrypted.data);
    results=run(Operation::unpack,root/"bad-in",root/"bad-out");
    require(results.size()==2 && results[0].failure && results[1].failure &&
            results[0].artifact_path!=results[1].artifact_path,"colliding artifacts were dropped");
    for(const auto& result:results)
        require(read(root/"bad-out"/result.artifact_path)==decrypted.data,"collision changed checkpoint bytes");
    write(root/"first-in/invalid.nxs",bytes("invalid"));
    results=run(Operation::unpack,root/"first-in",root/"first-out");
    require(results[0].failure && results[0].artifact_path.empty() && !fs::exists(root/"first-out/_failed"),"invalid input manufactured an intermediate");

    const auto boolean=bool_constant(compiled.data);
    auto rejected=worker.decompile(boolean);
    require(rejected.error && rejected.failure_kind==FailureKind::unverified && !rejected.data.empty(),"both compilable candidates must be unverified");
    write(root/"bool-in/item.pyc",boolean);
    write(root/"bool-out/_unverified/preserve.txt",bytes("old"));
    fs::create_directories(root/"bool-out/_unverified_1");
    results=run(Operation::decompile,root/"bool-in",root/"bool-out");
    require(results[0].failure && results[0].failure->kind==FailureKind::unverified && results[0].artifact_path==fs::path("_unverified_2/item.py"),"standalone unverified tree");
    require(!fs::exists(root/"bool-out/item.py") && !fs::exists(root/"bool-out/_failed"),"unverified source published as success/failure intermediate");
    auto obfuscated=worker.obfuscate(boolean);require(!obfuscated.error,"bool opcode encoding");
    auto boolenc=worker.encrypt(obfuscated.data,"qa/bool.py");require(!boolenc.error,"bool encryption");
    write(root/"bool-enc/item.nxs",boolenc.data);
    results=run(Operation::unpack,root/"bool-enc",root/"bool-unpacked");
    require(results[0].failure && results[0].failure->kind==FailureKind::unverified && results[0].artifact_path==fs::path("_unverified/qa/bool.py"),"unpack unverified tree");
    auto crash_recovery=worker.unpack(boolenc.data,{},true,{},ProcessingStage::uncompyle6);
    require(crash_recovery.error && crash_recovery.artifact==ArtifactKind::intermediate && !crash_recovery.data.empty(),"crash recovery re-entered decompiler");
    auto forced_reject=worker.unpack(boolenc.data,{},true);
    require(forced_reject.error && forced_reject.failure_kind==FailureKind::failed && forced_reject.artifact==ArtifactKind::intermediate,"missing pycdc candidate incorrectly counted as dual verification rejection");

    auto* runtime=PyImport_AddModule("nxscriptpp_runtime");
    auto* old=PyObject_GetAttrString(runtime,"fallback_source");require(old,"fallback hook fixture");
    auto* globals=PyModule_GetDict(runtime);
    auto* executed=PyRun_String("def fallback_source(code):\n    raise RuntimeError('fixture refusal')\n",Py_file_input,globals,globals);
    require(executed,"installing refusal fixture");Py_DECREF(executed);
    auto mixed=worker.unpack(boolenc.data);
    PyObject_SetAttrString(runtime,"fallback_source",old);Py_DECREF(old);
    require(mixed.error && mixed.failure_kind==FailureKind::failed && mixed.artifact==ArtifactKind::intermediate,"mixed tool/rejection failure belongs in failed");
}
}
int main(int argc,char** argv) {
    if (argc==2 && std::string(argv[1])==worker_mode_argument) return worker_main();
    const auto root=fs::temp_directory_path()/("nxscriptpp-compound-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {check(root);fs::remove_all(root);std::cout<<"Compound pipelines, artifacts, classification, IPC and paths passed\n";}
    catch(const std::exception& e){std::cerr<<e.what()<<" (fixtures: "<<root<<")\n";return 1;}
}

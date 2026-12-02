#!/usr/bin/env python3
"""Sample, audit and retain failure-only decompilation workloads (Linux developer tool).

Build the project first. Diagnostic copies record backend decisions; production
sources are never edited. The default pipeline uses the actual master/workers.
"""
import argparse
import collections
import errno
import hashlib
import json
import os
from pathlib import Path
import random
import re
import resource
import shlex
import signal
import shutil
import subprocess
import threading
import time

ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n')


def sample(args):
    population = sorted(args.corpus.resolve().glob('*.nxs'), key=lambda p: (p.stat().st_size, p.name))
    if not 1 <= args.count <= len(population):
        raise ValueError('sample count must be within corpus size')
    included = json.loads(args.include.read_text())['sample'] if args.include else []
    include = {Path(row['file']).resolve(): row for row in included}
    if len(include) != len(included) or len(include) > args.count or not include.keys() <= set(population):
        raise ValueError('included sample has duplicates, missing files or exceeds sample count')
    for path, row in include.items():
        if digest(path) != row['sha256']:
            raise ValueError('included input changed: ' + str(path))
    rng = random.Random(args.seed)
    selected = []
    for decile in range(10):
        bucket = population[len(population)*decile//10:len(population)*(decile+1)//10]
        anchors = [p for p in bucket if p in include]
        # Decile boundaries place the extra population entries in different
        # buckets from the sample quotas. A full audit takes every bucket.
        quota = len(bucket) if args.count == len(population) else args.count//10 + (decile < args.count % 10)
        if len(anchors) > quota:
            raise ValueError('included sample exceeds size-decile quota')
        paths = anchors + rng.sample([p for p in bucket if p not in include], quota-len(anchors))
        selected.extend(dict(file=str(p), bytes=p.stat().st_size, size_decile=decile+1,
                             sha256=digest(p)) for p in paths)
    rng.shuffle(selected)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    write_json(args.output, dict(seed=args.seed, population=len(population),
        included_sample=str(args.include.resolve()) if args.include else None,
        included_count=len(include), sample=selected))
    print('SAMPLED', len(selected), 'including', len(include), 'prior inputs', flush=True)


def replace_once(source, before, after):
    if source.count(before) != 1:
        raise ValueError('audit instrumentation needs updating: ' + before[:100])
    return source.replace(before, after)


def build_probe(build, work):
    # Record real verifier outcomes, including failed compact and ordinary candidates.
    source = (ROOT/'src/worker/tools/python_tools.cpp').read_text()
    source = replace_once(source, '#include "python_tools.h"',
        '#include "python_tools.h"\n#include <cstdio>\nextern unsigned long long audit_job_id;\nvoid audit_error(const char*, const char*);\n[[noreturn]] void audit_memory_failure() noexcept;')
    source = replace_once(source, '    return verify_code_objects(left.get(), right.get(), miss);', '''    const auto result = verify_code_objects(left.get(), right.get(), miss);
    std::fprintf(stderr, "AUDIT VERIFY %llu %d %d\\n", audit_job_id, int(result.status), int(result.stage));
    audit_error("VERIFY_REASON", result.reason);
    return result;''')
    source = replace_once(source, '    PyErr_NormalizeException(&type, &value, &traceback);',
        '    if (type && PyErr_GivenExceptionMatches(type, PyExc_MemoryError)) audit_memory_failure();\n    PyErr_NormalizeException(&type, &value, &traceback);')
    (work/'python_tools.cpp').write_text(source)
    source = (ROOT/'src/worker/worker_main.cpp').read_text()
    source = replace_once(source, '#include "worker_main.h"',
        '#include "worker_main.h"\nextern unsigned long long audit_job_id;\nvoid audit_error(const char*, const char*);\n[[noreturn]] void audit_memory_failure() noexcept;')
    source = replace_once(source, '        const auto started = std::chrono::steady_clock::now();', '''        audit_job_id = message.id;
        std::fprintf(stderr, "AUDIT BEGIN %llu %lu\\n", audit_job_id, static_cast<unsigned long>(getpid()));
        const auto started = std::chrono::steady_clock::now();''')
    source = replace_once(source, '            result = execute_job(worker, job, message.id, [&](DecompileStage stage, const std::filesystem::path& path) {', '''            result = execute_job(worker, job, message.id, [&](DecompileStage stage, const std::filesystem::path& path) {
                std::fprintf(stderr, "AUDIT STAGE %llu %d\\n", audit_job_id, int(stage));''')
    source = replace_once(source, '        ipc::write_frame(output, ipc::encode_result_frame(result));', '''        if (result.failure) audit_error("JOB_ERROR", result.failure->message.c_str());
        std::fprintf(stderr, "AUDIT END %llu %d\\n", audit_job_id, int(result.failure.has_value()));
        ipc::write_frame(output, ipc::encode_result_frame(result));''')
    source = replace_once(source, '        } catch (const std::exception& error) {',
        '        } catch (const std::exception& error) {\n            if (dynamic_cast<const std::bad_alloc*>(&error)) audit_memory_failure();')
    (work/'worker_main.cpp').write_text(source)
    source = (ROOT/'src/worker/worker.cpp').read_text()
    source = '''#include <cstdlib>
#include <string>
extern void audit_error(const char*, const char*);
[[noreturn]] void audit_memory_failure() noexcept;
extern void audit_candidate(const void*, std::size_t) noexcept;
static const std::string audit_backend = std::getenv("NXSCRIPTPP_AUDIT_BACKEND") ?
    std::getenv("NXSCRIPTPP_AUDIT_BACKEND") : "pipeline";
''' + source
    worker_begin = source.index('WorkerResult Worker::decompile(')
    worker_end = source.index('WorkerResult Worker::compile(', worker_begin)
    worker_prefix, worker_suffix = source[:worker_begin], source[worker_end:]
    source = source[worker_begin:worker_end]
    source = replace_once(source, '                const auto verification = _python_tools->verify(original, source, &miss);',
        '                audit_candidate(source.data(), source.size());\n                const auto verification = _python_tools->verify(original, source, &miss);')
    source = replace_once(source, '    if (!force_uncompyle6) {',
        '    if (!force_uncompyle6 && audit_backend != "uncompyle6") {')
    source = replace_once(source, '''            } catch (const std::exception&) {
                // Invalid output can still have a verified alternate layout.''', '''            } catch (const std::exception& error) {
                if (dynamic_cast<const std::bad_alloc*>(&error)) audit_memory_failure();
                audit_error("FAST_ERROR", error.what());
                // Invalid output can still have a verified alternate layout.''')
    source = replace_once(source, '    if (progress) progress(DecompileStage::uncompyle6, {});', '''    if (audit_backend == "pycdc")
        throw std::runtime_error("audit: pycdc candidate not accepted");
    if (progress) progress(DecompileStage::uncompyle6, {});''')
    (work/'worker.cpp').write_text(worker_prefix + source + worker_suffix)
    # Job I/O now returns failures directly; retain the audit's poisoned-worker
    # exit on allocation failure before that error can be turned into a result.
    source = (ROOT/'src/worker/job_io.cpp').read_text()
    source = replace_once(source, '#include "job_io.h"',
        '#include "job_io.h"\n[[noreturn]] void audit_memory_failure() noexcept;')
    source = replace_once(source, '    } catch (const std::exception& error) {\n        report.failure =',
        '    } catch (const std::exception& error) {\n        if (dynamic_cast<const std::bad_alloc*>(&error)) audit_memory_failure();\n        report.failure =')
    (work/'job_io.cpp').write_text(source)
    source = (ROOT/'src/master.cpp').read_text()
    source = '#include <cstdlib>\n#include <cstdio>\n' + source
    source = replace_once(source, '    const auto output_root = std::filesystem::absolute(_options.output);',
        '    const auto output_root = std::filesystem::absolute(_options.output);\n    unsigned completed_jobs = 0;\n    const auto* recycle_env = std::getenv("NXSCRIPTPP_AUDIT_RECYCLE");\n    const auto recycle_after = recycle_env ? std::strtoul(recycle_env, nullptr, 10) : 32;')
    source = replace_once(source, '            if (!retry) break;\n        }\n    }\n\n    const auto stop', r'''            if (!retry) break;
        }
        if (recycle_after && ++completed_jobs % recycle_after == 0 && _next_job < _jobs.size()) {
            const auto stop = ipc::encode_stop_frame();
            co_await asio::async_write(worker.input, asio::buffer(stop), asio::use_awaitable);
            worker.input.close();
            co_await worker.child.async_wait(asio::use_awaitable);
            worker.output.close();
            worker.input = asio::writable_pipe(_io_context);
            worker.output = asio::readable_pipe(_io_context);
            worker.diagnostics = std::make_shared<asio::readable_pipe>(_io_context);
            const auto executable = boost::process::v2::ext::exe(boost::process::v2::current_pid());
            worker.child = boost::process::v2::process(_io_context, executable,
                {worker_mode_argument}, boost::process::v2::process_stdio{worker.input, worker.output, *worker.diagnostics});
            asio::co_spawn(_io_context, drain_diagnostics(worker.diagnostics, worker.id), asio::detached);
            std::fprintf(stderr, "AUDIT RECYCLE %u\n", completed_jobs);
        }
    }

    const auto stop''')
    (work/'master.cpp').write_text(source)
    commands = json.loads((build/'compile_commands.json').read_text())
    original = shlex.split(next(c['command'] for c in commands if Path(c['file']) == ROOT/'src/master.cpp'))
    command = ['c++', '-std=c++23', '-O2', '-I', str(ROOT/'src'), '-I', str(ROOT), '-iquote', str(ROOT/'src/worker'),
               '-iquote', str(ROOT/'src/worker/tools'), '-isystem', str(build/'_deps/python273_source-src/Include'),
               '-isystem', str(build/'lib/python273/config')]
    i = 0
    while i < len(original):
        if original[i].startswith(('-I', '-D')):
            command.append(original[i])
        elif original[i] == '-isystem':
            command += original[i:i+2]
            i += 1
        i += 1
    command += [str(ROOT/'tools/audit/probe.cpp')]
    command += [str(work/name) for name in ['python_tools.cpp', 'worker_main.cpp', 'worker.cpp', 'master.cpp', 'job_io.cpp']]
    obj = build/'CMakeFiles/nxscriptpp.dir'
    command += [str(obj/(name+'.o')) for name in ['src/ipc/protocol.cpp',
        'src/worker/tools/verify.cpp', 'src/worker/tools/literal_compaction.cpp', 'src/worker/tools/marshal.cpp',
        'src/worker/tools/opcode.cpp', 'src/worker/tools/pycdc.cpp', 'src/worker/tools/rotor.cpp', 'lib/rotor/rotor_core.c']]
    command += [str(build/name) for name in ['_deps/boost-build/libs/process/libboost_process.a',
        '_deps/boost-build/libs/date_time/libboost_date_time.a', '_deps/boost-build/libs/container/libboost_container.a',
        '_deps/boost-build/libs/context/libboost_context.a', 'lib/python273/libpython273.a',
        '_deps/pycdc_source-build/libpycdc_embed.a', '_deps/zlib_source-build/libz.a',
        'libnxscriptpp_archive.a', '_deps/npkextpp_source-build/src/core/libnpk_core.a',
        '_deps/npkextpp_source-build/lib/libnpk_lz4.a',
        '_deps/zstd_source-build/lib/libzstd.a', '_deps/libdeflate_source-build/libdeflate.a']]
    command += ['-lm', '-ldl', '-pthread', '-o', str(work/'probe')]
    subprocess.run(command, cwd=build, check=True)
    files = ['src/worker/worker.cpp', 'src/worker/worker_main.cpp', 'src/worker/job_io.cpp', 'src/worker/tools/python_tools.cpp',
             'src/master.cpp', 'src/master.h', 'src/statistics.h', 'src/run_observer.h', 'src/processing_stage.h', 'src/decompile_stage.h',
             'src/ipc/protocol.cpp', 'src/ipc/job_wire.h', 'src/ipc/result_wire.h', 'src/ipc/failure.h',
             'src/worker/tools/verify.cpp', 'src/worker/tools/literal_compaction.cpp', 'src/worker/tools/opcode.cpp',
             'src/worker/tools/pycdc.cpp', 'src/worker/tools/python_resources.h', 'tools/audit/probe.cpp',
             'tools/audit_decompilation.py']
    files += ['lib/pycdc/CMakeLists.txt', 'lib/pycdc/SOURCE.json', 'lib/npkextpp/SOURCE.json',
              'src/archive/archive_input.cpp', 'src/archive/archive_input.h']
    # Hash the actual compiled fork sources, including a development checkout.
    # A repository pin alone would miss uncommitted edits in that checkout.
    fork_source = Path(next(c['file'] for c in commands if Path(c['file']).name == 'ASTree.cpp')).parent
    files += [str(fork_source/'CMakeLists.txt')]
    files += [str(p) for p in sorted(fork_source.rglob('*'))
              if p.is_file() and p.suffix in ('.cpp', '.h', '.inl') and 'CMakeFiles' not in p.parts]
    write_json(work/'source_hashes.json', {name: digest(ROOT/name) for name in files})


def child_limits(memory_mib):
    def apply():
        if memory_mib:
            limit = memory_mib * 1024 * 1024
            resource.setrlimit(resource.RLIMIT_AS, (limit, limit))
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    return apply


def resident_mib(pid):
    try:
        pages = int(Path('/proc/%d/statm' % pid).read_text().split()[1])
        return pages * os.sysconf('SC_PAGE_SIZE') / (1024 * 1024)
    except (OSError, ValueError, IndexError):
        return 0


def prepare(manifest, work, probe, memory_mib):
    missing = []
    rows = manifest['sample']
    names = [Path(row['file']).name for row in rows]
    if len(set(names)) != len(names):
        raise ValueError('input basenames must be unique')
    with (work/'prepared.tsv').open('w') as log:
        for row in rows:
            path = Path(row['file'])
            if digest(path) != row['sha256']:
                raise ValueError('input hash changed: ' + str(path))
            cached = Path(row.get('prepared_file', '/nonexistent'))
            if cached.is_file() and digest(cached) == row.get('prepared_sha256'):
                target = work/'in'/path.with_suffix('.pyc').name
                try:
                    os.link(cached, target)
                except OSError as error:
                    if error.errno != errno.EXDEV:
                        raise
                    shutil.copy2(cached, target)
                log.write('PREP\t' + path.name + '\t' + row.get('embedded_path', '') + '\n')
            else:
                missing.append(str(path))
        log.flush()
        (work/'input-list.txt').write_text(''.join(p+'\n' for p in missing))
        subprocess.run([str(probe), 'prepare', str(work/'input-list.txt'), str(work/'in')], stdout=log, check=True, preexec_fn=child_limits(memory_mib))
    print('PREPARED', len(rows), 'inputs;', len(rows)-len(missing), 'from verified cache', flush=True)


def process_identity(pid):
    try:
        # A crashed worker's PID must not later identify an unrelated process.
        return Path('/proc/%d/stat' % pid).read_text().rsplit(')', 1)[1].split()[19]
    except (OSError, IndexError):
        return None


def execute(args, work):
    active = {}
    timed_out = []
    memory_events = []
    known_pids = {}
    peak_rss_mib = 0
    lock = threading.Lock()
    completed = 0
    start = time.monotonic()
    env = dict(os.environ, NXSCRIPTPP_AUDIT_BACKEND=args.backend, NXSCRIPTPP_AUDIT_RECYCLE=str(args.recycle_after))
    if args.save_candidates:
        (work/'candidates').mkdir()
        env['NXSCRIPTPP_AUDIT_CANDIDATES'] = str(work/'candidates')
    process = subprocess.Popen([str(work/'probe'), str(work/'in'), str(work/'out'), str(args.workers)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors='replace', bufsize=1,
        env=env, start_new_session=True, preexec_fn=child_limits(args.memory_mib))

    def read_stdout():
        with (work/'stdout.txt').open('w') as log:
            for line in process.stdout:
                log.write(line)
                log.flush()

    def read_stderr():
        nonlocal completed
        with (work/'stderr.txt').open('w') as log:
            for line in process.stderr:
                log.write(line)
                log.flush()
                event = re.search(r'AUDIT (BEGIN|STAGE|END) (\d+) (\d+)', line)
                fields = ('AUDIT ' + ' '.join(event.groups())).split() if event else []
                if fields[:2] == ['AUDIT', 'BEGIN']:
                    job, pid = map(int, fields[2:4])
                    with lock:
                        identity = process_identity(pid)
                        known_pids[pid] = identity
                        active[job] = dict(pid=pid, identity=identity, stage=None, since=time.monotonic())
                elif fields[:2] == ['AUDIT', 'STAGE']:
                    job, stage = map(int, fields[2:4])
                    with lock:
                        if job in active:
                            active[job].update(stage=stage, since=time.monotonic())
                elif fields[:2] == ['AUDIT', 'END']:
                    with lock:
                        active.pop(int(fields[2]), None)
                        completed += 1
                    if completed % 250 == 0:
                        print('COMPLETED', completed, 'attempts in', round(time.monotonic()-start, 1), 'seconds', flush=True)

    known_pids[process.pid] = process_identity(process.pid)
    threads = [threading.Thread(target=read_stdout), threading.Thread(target=read_stderr)]
    for thread in threads:
        thread.start()
    try:
        with (work/'timeouts.jsonl').open('w') as log:
            while process.poll() is None:
                time.sleep(.25)
                with lock:
                    rss = {pid: resident_mib(pid) for pid, identity in list(known_pids.items())
                           if identity is not None and process_identity(pid) == identity}
                    total_rss = sum(rss.values())
                    peak_rss_mib = max(peak_rss_mib, total_rss)
                    if args.total_memory_mib and total_rss > args.total_memory_mib and active:
                        job, state = max(active.items(), key=lambda item: rss.get(item[1]['pid'], 0))
                        if process_identity(state['pid']) == state['identity']:
                            event = dict(job=job, pid=state['pid'], stage=state['stage'],
                                         resource='group_rss', observed_mib=total_rss)
                            try:
                                os.kill(state['pid'], signal.SIGKILL)
                                memory_events.append(event)
                                log.write(json.dumps(event)+'\n')
                                log.flush()
                                print('MEMORY WATCHDOG', event, flush=True)
                            except ProcessLookupError:
                                pass
                            del active[job]
                    for job, state in list(active.items()):
                        if state['identity'] is None or process_identity(state['pid']) != state['identity']:
                            del active[job]
                            continue
                        elapsed = time.monotonic()-state['since']
                        if state['stage'] != 2 and args.stage_timeout and elapsed > args.stage_timeout:
                            event = dict(job=job, pid=state['pid'], stage=state['stage'], seconds=elapsed)
                            try:
                                os.kill(state['pid'], signal.SIGKILL)
                            except ProcessLookupError:
                                continue
                            timed_out.append(event)
                            log.write(json.dumps(event)+'\n')
                            log.flush()
                            print('WATCHDOG', event, flush=True)
                            del active[job]
    finally:
        if process.poll() is None:
            os.killpg(process.pid, signal.SIGTERM)
            process.wait()
        for thread in threads:
            thread.join()
        write_json(work/'run.json', dict(returncode=process.returncode,
            elapsed_seconds=time.monotonic()-start, backend=args.backend, workers=args.workers, recycle_after=args.recycle_after,
            stage_timeout_seconds=args.stage_timeout, timeout_attempts=timed_out,
            per_process_address_space_mib=args.memory_mib, group_rss_limit_mib=args.total_memory_mib,
            peak_monitored_group_rss_mib=peak_rss_mib, memory_limit_events=memory_events))
    if process.returncode:
        raise RuntimeError('audit process failed; retained logs in ' + str(work))


def unhex(text):
    return bytes.fromhex(text).decode('utf-8', errors='replace')


AUDIT_EVENT = re.compile(
    r'AUDIT (BEGIN|STAGE|VERIFY|VERIFY_REASON|FAST_ERROR|JOB_ERROR|MEMORY_ERROR|END) (\d+) ([^\r\n]*?)'
    r'(?=AUDIT (?:BEGIN|STAGE|VERIFY|VERIFY_REASON|FAST_ERROR|JOB_ERROR|MEMORY_ERROR|END) |\r?$)')


def audit_events(path):
    # The master can forward adjacent chunks from different diagnostic pipes on
    # one line. Track each event separately. A split hex detail can be partial;
    # stage, result and verification events are still checked independently.
    with path.open(errors='replace') as stream:
        for line in stream:
            for event in AUDIT_EVENT.finditer(line):
                kind, job, value = event.groups()
                fields = value.split()
                if kind in ('VERIFY_REASON', 'FAST_ERROR', 'JOB_ERROR', 'MEMORY_ERROR'):
                    hex_prefix = re.match(r'[0-9a-f]*', fields[0] if fields else '')[0]
                    yield kind, int(job), [hex_prefix[:len(hex_prefix) // 2 * 2]]
                else:
                    count = 2 if kind == 'VERIFY' else 1
                    if len(fields) >= count and all(field.isdecimal() for field in fields[:count]):
                        yield kind, int(job), [int(field) for field in fields[:count]]


def collect(work, summary_only=False):
    manifest = json.loads((work/'manifest.json').read_text())
    run = json.loads((work/'run.json').read_text())
    samples = {Path(row['file']).name: row for row in manifest['sample']}
    names_by_prepared_file = {Path(name).with_suffix('.pyc').name: name for name in samples}
    prepared, preparation_errors = {}, {}
    for line in (work/'prepared.tsv').read_text().splitlines():
        event, name, value = line.split('\t', 2)
        if event == 'PREP': prepared[name] = value
        else: preparation_errors[name] = unhex(value)
    jobs, final, retries = {}, {}, set()
    for line in (work/'stdout.txt').read_text().splitlines():
        fields = line.split('\t')
        if fields[0] == 'JOB': jobs[int(fields[1])] = names_by_prepared_file[Path(fields[2]).name]
        elif fields[0] == 'FINAL': final[int(fields[1])] = (bool(int(fields[2])), unhex(fields[3]))
        elif fields[0] == 'RETRY': retries.add(int(fields[1]))
    attempts = collections.defaultdict(list)
    for kind, job, fields in audit_events(work/'stderr.txt'):
        if kind == 'BEGIN':
            attempts[job].append(dict(pid=fields[0], stages=[], verifications=[], errors=[]))
            continue
        if not attempts[job]: continue
        attempt = attempts[job][-1]
        if kind == 'STAGE': attempt['stages'].append(fields[0])
        elif kind == 'VERIFY':
            stage = next((s for s in reversed(attempt['stages']) if s in (0, 1)), None)
            attempt['verifications'].append(dict(backend='pycdc' if stage == 0 else 'uncompyle6',
                status=fields[0], tier=fields[1]+1))
        elif kind == 'VERIFY_REASON' and attempt['verifications']:
            attempt['verifications'][-1]['reason'] = unhex(fields[0])
        elif kind == 'FAST_ERROR': attempt['errors'].append(unhex(fields[0]))
        elif kind == 'END': attempt['failed'] = bool(fields[0])
        elif kind == 'MEMORY_ERROR':
            attempt['resource_failure'] = True
            attempt['memory_stage'] = next((s for s in reversed(attempt['stages']) if s != 2), None)
        elif kind == 'JOB_ERROR': attempt['error_message'] = unhex(fields[0])
    for event in run['timeout_attempts']:
        matching = [a for a in attempts[event['job']] if a['pid'] == event['pid']]
        if matching: matching[-1]['timeout_stage'] = event['stage']

    for event in run.get('memory_limit_events', []):
        matching = [a for a in attempts[event['job']] if a['pid'] == event['pid']]
        if matching: matching[-1]['memory_stage'] = event['stage']

    def backend_outcome(history, backend, failed, message):
        stage = 0 if backend == 'pycdc' else 1
        relevant = [a for a in history if stage in a['stages']]
        if not relevant: return 'not_attempted'
        verifications = [v for a in relevant for v in a['verifications'] if v['backend'] == backend]
        if any(v['status'] == 0 for v in verifications): return 'accepted'
        if any(a.get('memory_stage', -1) == stage for a in relevant): return 'memory_limit'
        if any(a.get('timeout_stage', -1) == stage for a in relevant): return 'timeout'
        if any('failed' not in a and next((s for s in reversed(a['stages']) if s != 2), None) == stage for a in relevant):
            return 'process_crash'
        error = next((e for a in relevant for e in a['errors']), '') if stage == 0 else message
        if any(term in error for term in ('MemoryError', 'std::bad_alloc', 'Cannot allocate memory')): return 'memory_limit'
        if error.startswith('compiling source:'): return 'compile_error'
        if verifications: return 'verification_rejected'
        return 'tool_error'

    rows = []
    for job, name in jobs.items():
        if job not in final:
            raise RuntimeError('missing final result for job ' + str(job))
        failed, message = final[job]
        history = attempts[job]
        fast = backend_outcome(history, 'pycdc', failed, message)
        fallback = backend_outcome(history, 'uncompyle6', failed, message)
        accepted_by = None if failed else ('pycdc' if fast == 'accepted' else 'uncompyle6')
        rows.append(dict(file=name, job=job, failed=failed, message=message, pycdc=fast,
            uncompyle6=fallback, accepted_by=accepted_by, retried=job in retries,
            memory_limited=any(a.get('resource_failure') for a in history), attempts=history))
    for name, error in preparation_errors.items():
        rows.append(dict(file=name, failed=True, message=error, pycdc='not_attempted',
            uncompyle6='not_attempted', accepted_by=None, preparation_failed=True, attempts=[]))
    if set(r['file'] for r in rows) != set(samples) or len(rows) != len(samples):
        raise RuntimeError('audit did not account for every sampled input exactly once')
    if len(list((work/'out').glob('*.py'))) != sum(not row['failed'] for row in rows):
        raise RuntimeError('accepted output count differs from final result count')
    summary = dict(inputs=len(rows), accepted=sum(not row['failed'] for row in rows),
        failed=sum(row['failed'] for row in rows), pycdc=dict(collections.Counter(r['pycdc'] for r in rows)),
        uncompyle6=dict(collections.Counter(r['uncompyle6'] for r in rows)),
        preparation_failed=len(preparation_errors), restarted_jobs=len(retries), run=run)
    summary['successful_tiers'] = {backend: [sum(v['tier'] == tier and v['status'] == 0
        for r in rows if r['accepted_by'] == backend
        for v in [next(v for a in reversed(r['attempts']) for v in reversed(a['verifications'])
                       if v['backend'] == backend and v['status'] == 0)]) for tier in (1, 2, 3)]
        for backend in ('pycdc', 'uncompyle6')}
    (work/'results.jsonl').write_text(''.join(json.dumps(row)+'\n' for row in rows))
    groups = {
        'pycdc_failed': [r for r in rows if r['pycdc'] not in ('accepted', 'not_attempted')],
        'pycdc_only_failed': [r for r in rows if r['pycdc'] not in ('accepted', 'not_attempted') and r['uncompyle6'] == 'accepted'],
        'uncompyle6_failed': [r for r in rows if r['uncompyle6'] not in ('accepted', 'not_attempted')],
        'unresolved': [r for r in rows if r['failed']],
        'both_failed': [r for r in rows if r['failed'] and r['pycdc'] in ('verification_rejected', 'compile_error', 'tool_error')
                        and r['uncompyle6'] in ('verification_rejected', 'compile_error', 'tool_error')],
        'incomplete': [r for r in rows if r['failed'] and (r.get('memory_limited') or (not r.get('preparation_failed') and r['pycdc'] == r['uncompyle6'] == 'not_attempted') or r['pycdc'] in ('timeout', 'process_crash', 'memory_limit')
                       or r['uncompyle6'] in ('timeout', 'process_crash', 'memory_limit'))],
        'preparation_failed': [r for r in rows if r.get('preparation_failed')],
    }
    summary['failure_sets'] = {name: len(group) for name, group in groups.items()}
    if summary_only:
        # For disposable baseline runs, retain the counts and paired outcomes
        # without rereading every failed input to build cache manifests.
        write_json(work/'summary.json', summary)
        print(json.dumps(summary, indent=2), flush=True)
        return summary
    (work/'failure_sets').mkdir(exist_ok=True)
    for name, group in groups.items():
        selected = []
        for row in group:
            source = dict(samples[row['file']])
            cached = work/'in'/Path(row['file']).with_suffix('.pyc').name
            if cached.is_file(): source.update(prepared_file=str(cached), prepared_sha256=digest(cached), embedded_path=prepared[row['file']])
            source['baseline'] = {k: row.get(k) for k in ('pycdc', 'uncompyle6', 'accepted_by', 'message')}
            selected.append(source)
        write_json(work/'failure_sets'/(name+'.json'), dict(selection=name, parent_manifest=str(work/'manifest.json'),
            parent_manifest_sha256=digest(work/'manifest.json'), sample=selected))
    write_json(work/'summary.json', summary)
    print(json.dumps(summary, indent=2), flush=True)
    return summary


def run(args):
    work = args.work_dir.resolve()
    work.mkdir(parents=True, exist_ok=False)
    (work/'in').mkdir()
    (work/'out').mkdir()
    manifest = json.loads(args.manifest.read_text())
    write_json(work/'manifest.json', manifest)
    build_probe(args.build.resolve(), work)
    prepare(manifest, work, work/'probe', args.memory_mib)
    execute(args, work)
    collect(work)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('sample')
    p.add_argument('--corpus', type=Path, required=True)
    p.add_argument('--count', type=int, default=10000)
    p.add_argument('--seed', type=int, default=20261124)
    p.add_argument('--include', type=Path)
    p.add_argument('--output', type=Path, required=True)
    p.set_defaults(action=sample)
    p = commands.add_parser('run')
    p.add_argument('--manifest', type=Path, required=True)
    p.add_argument('--work-dir', type=Path, required=True)
    p.add_argument('--build', type=Path, default=ROOT/'out/build')
    p.add_argument('--backend', choices=['pipeline', 'pycdc', 'uncompyle6'], default='pipeline')
    p.add_argument('--workers', type=int, default=2)
    p.add_argument('--recycle-after', type=int, default=32, help='audit-only worker recycling; 0 disables')
    p.add_argument('--memory-mib', type=int, default=768, help='inherited per-process address-space limit; 0 disables')
    p.add_argument('--total-memory-mib', type=int, default=1536, help='group RSS watchdog limit; 0 disables')
    p.add_argument('--save-candidates', action='store_true', help='retain pycdc source candidates for diagnosis')
    p.add_argument('--stage-timeout', type=float, default=300, help='audit watchdog per stage; 0 disables')
    p.set_defaults(action=run)
    p = commands.add_parser('collect')
    p.add_argument('--work-dir', type=Path, required=True)
    p.add_argument('--summary-only', action='store_true', help='skip preparing failure-set manifests')
    p.set_defaults(action=lambda args: collect(args.work_dir.resolve(), args.summary_only))
    args = parser.parse_args()
    if getattr(args, 'workers', 1) < 1 or any(
            getattr(args, name, 0) < 0 for name in ('stage_timeout', 'memory_mib', 'total_memory_mib')):
        parser.error('workers must be positive and timeout and memory limits nonnegative')
    args.action(args)


if __name__ == '__main__':
    main()

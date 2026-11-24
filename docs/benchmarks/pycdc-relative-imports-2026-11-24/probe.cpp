#include "master.h"
#include "worker/worker.h"
#include "worker/worker_main.h"
#include "worker/tools/opcode.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
unsigned long long audit_job_id=0;
int main(int argc,char** argv) {
 try {
  if(argc==2 && std::string(argv[1])==nxscriptpp::worker_mode_argument) return nxscriptpp::worker_main();
  if(argc==4 && std::string(argv[1])=="prepare") {
   nxscriptpp::Worker worker;
   std::ifstream list(argv[2]);std::string path;
   std::filesystem::create_directories(argv[3]);
   while(std::getline(list,path)) {
    std::ifstream input(path,std::ios::binary);
    nxscriptpp::Buffer enc{std::istreambuf_iterator<char>(input),{}};
    auto decrypted=worker.decrypt(std::move(enc));
    if(decrypted.error)throw std::runtime_error(*decrypted.error);
    auto payload=nxscriptpp::deobfuscate(std::span(decrypted.data).subspan(8));
    const auto output=std::filesystem::path(argv[3])/(std::filesystem::path(path).stem().string()+".pyc");
    std::ofstream file(output,std::ios::binary);const unsigned char header[]={3,0xf3,13,10,0,0,0,0};
    file.write(reinterpret_cast<const char*>(header),8);file.write(reinterpret_cast<const char*>(payload.data()),payload.size());
    if(!file)throw std::runtime_error("preparation write failed");
    std::cout<<"PREP\t"<<std::filesystem::path(path).filename().string()<<'\t'<<decrypted.path.generic_string()<<'\n';
   }
   return 0;
  }
  if(argc!=3)throw std::runtime_error("expected input and output directories");
  nxscriptpp::Options options; options.operation=nxscriptpp::Operation::decompile; options.input=argv[1];options.output=argv[2];
  nxscriptpp::Master master(options,6);
  for(const auto& job:master.get_jobs())std::cout<<"JOB\t"<<job.id<<'\t'<<job.path.filename().string()<<std::endl;
  master.init_workers(6);master.run();
  for(const auto& result:master.get_results()) {
   std::cout<<"FINAL\t"<<result.id<<'\t'<<bool(result.failure)<<'\t'<<(result.failure?result.failure->message:"")<<std::endl;
  }
  for(const auto& job:master.get_jobs())if(job.force_uncompyle6)std::cout<<"RETRY\t"<<job.id<<std::endl;
 }catch(const std::exception& e){std::cerr<<"AUDIT FATAL "<<e.what()<<std::endl;return 1;}
}

#include "worker/worker.h"
#include "worker/tools/python_tools.h"
#include "worker/tools/pycdc.h"
#include "worker/tools/opcode.h"
#include <Python.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
std::size_t audit_exact=0,audit_norm=0,audit_graph=0,audit_unsupported=0;
int main(int argc,char**argv) {
 Py_FrozenFlag=1;Py_IgnoreEnvironmentFlag=1;Py_NoSiteFlag=1;Py_DontWriteBytecodeFlag=1;Py_InitializeEx(0);
 std::string stage="decrypt";
 try {
  nxscriptpp::Worker worker;
  std::ifstream file(argv[1],std::ios::binary);
  nxscriptpp::Buffer data{std::istreambuf_iterator<char>(file),{}};
  auto decrypted=worker.decrypt(std::move(data));
  if(decrypted.error)throw std::runtime_error(*decrypted.error);
  std::cout<<"PATH\t"<<decrypted.path.generic_string()<<std::endl;
  stage="deobfuscate";
  auto payload=nxscriptpp::deobfuscate(std::span(decrypted.data).subspan(8));
  nxscriptpp::Buffer pyc{3,0xf3,13,10,0,0,0,0};pyc.insert(pyc.end(),payload.begin(),payload.end());
  nxscriptpp::PythonTools python;nxscriptpp::Pycdc pycdc;
  stage="pycdc";auto fast=pycdc.decompile(pyc);nxscriptpp::Buffer source(fast.begin(),fast.end());
  for(auto byte:source)if(byte>=128){const std::string cookie="# coding: utf-8\n";source.insert(source.begin(),cookie.begin(),cookie.end());break;}
  auto verify=[&](const char* route) {
   stage=std::string(route)+"_compile_verify";
   audit_exact=audit_norm=audit_graph=audit_unsupported=0;
   const auto start=std::chrono::steady_clock::now();
   try {
    auto result=python.verify(payload,source);
    std::cout<<"RESULT\t"<<route<<'\t'<<int(result.status)<<'\t'<<int(result.stage)<<'\t'<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<'\t'<<result.reason<<std::endl;
    std::cout<<"COUNTS\t"<<route<<'\t'<<audit_exact<<'\t'<<audit_norm<<'\t'<<audit_graph<<'\t'<<audit_unsupported<<std::endl;
    return static_cast<bool>(result);
   } catch(...) {
    std::cout<<"COUNTS\t"<<route<<'\t'<<audit_exact<<'\t'<<audit_norm<<'\t'<<audit_graph<<'\t'<<audit_unsupported<<std::endl;throw;
   }
  };
  if(!verify("pycdc")){stage="fallback_decompile";source=python.decompile(payload);if(!verify("fallback"))std::cout<<"REJECT\tverification"<<std::endl;}
 }catch(const std::exception&e){std::cout<<"ERROR\t"<<stage<<'\t'<<e.what()<<std::endl;}
 Py_Finalize();
}

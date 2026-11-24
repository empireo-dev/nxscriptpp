#include "worker/tools/python_tools.h"
#include "worker/tools/pycdc.h"
#include "worker/tools/literal_compaction.h"
#include <Python.h>
#include <marshal.h>
#include <code.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <memory>
std::string diagnostic_prefix;
void write(const std::string& path,const std::string& bytes){std::ofstream f(path,std::ios::binary);f.write(bytes.data(),bytes.size());}
int main(int argc,char**argv){
 Py_FrozenFlag=1;Py_IgnoreEnvironmentFlag=1;Py_NoSiteFlag=1;Py_DontWriteBytecodeFlag=1;Py_InitializeEx(0);
 int status=0;
 try{
  nxscriptpp::PythonTools python;
  std::ifstream input(argv[1],std::ios::binary);std::vector<std::uint8_t> pyc{std::istreambuf_iterator<char>(input),{}};
  auto payload=std::span(pyc).subspan(8);
  PyObject* code=PyMarshal_ReadObjectFromString(reinterpret_cast<char*>(payload.data()),payload.size());if(!code)throw std::runtime_error("load failed");
  auto* function=PyObject_GetAttrString(PyImport_AddModule("nxscriptpp_runtime"),"fallback_source");
  if(argc>3) {
   diagnostic_prefix=std::string(argv[2])+".pycdc";
   try {
    nxscriptpp::Pycdc fast;auto source=fast.decompile(pyc);
    for(unsigned char c:source)if(c>=128){source="# coding: utf-8\n"+source;break;}
    write(diagnostic_prefix+".py",source);
    std::vector<std::uint8_t> bytes(source.begin(),source.end());
    auto rebuilt=python.compile(bytes,PyString_AS_STRING(reinterpret_cast<PyCodeObject*>(code)->co_filename));
    write(diagnostic_prefix+".marshal",std::string(rebuilt.begin(),rebuilt.end()));
    auto verification=python.verify(payload,bytes);
    std::cout<<"PYCDC "<<int(verification.status)<<" "<<verification.reason<<std::endl;
   }catch(const std::exception& e){std::cout<<"PYCDC_ERROR "<<e.what()<<std::endl;}
  }
  for(int compact=0;compact<2 && argc<=3;++compact){
   try{
    nxscriptpp::LiteralCompaction reduced(code);
    diagnostic_prefix=std::string(argv[2])+(compact?".compact":".ordinary");
    if(compact&&!reduced.get_changed()){std::cout<<"UNCHANGED\n";continue;}
    auto* result=PyObject_CallFunctionObjArgs(function,compact?reduced.get_code():code,nullptr);
    if(!result){PyErr_Print();throw std::runtime_error("render failed");}
    std::string source(PyString_AS_STRING(result),PyString_GET_SIZE(result));Py_DECREF(result);
    if(compact)source=reduced.restore(source);
    write(diagnostic_prefix+".py",source);
    std::vector<std::uint8_t> bytes(source.begin(),source.end());
    auto rebuilt=python.compile(bytes,PyString_AS_STRING(reinterpret_cast<PyCodeObject*>(code)->co_filename));
    write(diagnostic_prefix+".marshal",std::string(rebuilt.begin(),rebuilt.end()));
    auto verification=python.verify(payload,bytes);
    std::cout<<"RESULT "<<compact<<' '<<int(verification.status)<<' '<<int(verification.stage)<<' '<<verification.reason<<std::endl;
   }catch(const std::exception&e){std::cout<<"ERROR "<<compact<<' '<<e.what()<<std::endl;}
  }
  Py_DECREF(function);Py_DECREF(code);
 }catch(const std::exception&e){std::cerr<<e.what()<<std::endl;status=1;}
 Py_Finalize();return status;
}

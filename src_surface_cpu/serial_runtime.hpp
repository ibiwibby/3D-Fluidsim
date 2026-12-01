#pragma once
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <utility>
#ifdef _OPENMP
#include <omp.h>
#endif
using std::isfinite;
// Explicit serial execution: no CUDA runtime, OpenMP, or worker threads.
template<class Function,class... Args>
inline void serial_pass(Function function,int count,Args... args){
    for(int cell=0;cell<count;++cell)function(cell,args...);
}
// Each call finishes the entire pass before the next pass can read its output.
template<class Function,class... Args>
inline void cell_pass(int threads,Function function,int count,Args... args){
#ifdef _OPENMP
    if(threads>1){
        #pragma omp parallel for num_threads(threads) schedule(static)
        for(int cell=0;cell<count;++cell)function(cell,args...);
        return;
    }
#else
    (void)threads;
#endif
    serial_pass(function,count,args...);
}
inline bool host_allocate(void** p,std::size_t bytes){*p=std::malloc(bytes);return *p!=nullptr;}
inline void host_free(void* p){std::free(p);}
enum CopyDirection { HostCopy };
inline bool host_copy(void* dest,const void* source,std::size_t bytes,CopyDirection){std::memcpy(dest,source,bytes);return true;}
inline bool host_zero(void* dest,int value,std::size_t bytes){std::memset(dest,value,bytes);return true;}
// Validation counters preserve the old-value semantics of the GPU atomics.
inline int serial_exchange(int* p,int value){int old=*p;*p=value;return old;}
inline int serial_add(int* p,int value){int old=*p;*p+=value;return old;}
inline int serial_compare_exchange(int* p,int expected,int value){int old=*p;if(old==expected)*p=value;return old;}

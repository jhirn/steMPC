// times the model's heavy ops at their real shapes
#include "ggml.h"
#include "ggml-backend.h"
#include "ggml-alloc.h"
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>
#include <string>
static unsigned long long R=88172645463325252ull; static float rnd(){R^=R<<13;R^=R>>7;R^=R<<17;return (R>>40)/16777216.f-.5f;}
static double now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
int main(int c,char**v){ bool cpu=getenv("BSR_FORCE_CPU"); const char*only=c>1?v[1]:"";
 ggml_backend_t b=cpu?ggml_backend_init_by_type(GGML_BACKEND_DEVICE_TYPE_CPU,nullptr):ggml_backend_init_best(); printf("backend %s\n",ggml_backend_name(b));
 auto run=[&](std::string n,double gflop,std::function<ggml_tensor*(ggml_context*)> f){ if(*only&&n.find(only)==std::string::npos)return;
  ggml_init_params p{16*1024*1024,nullptr,true}; auto*x=ggml_init(p); auto*o=f(x); auto*g=ggml_new_graph(x); ggml_build_forward_expand(g,o);
  auto*buf=ggml_backend_alloc_ctx_tensors(x,b); if(!buf){printf("%s alloc fail\n",n.c_str());return;}
  for(auto*t=ggml_get_first_tensor(x);t;t=ggml_get_next_tensor(x,t)) if(t->op==GGML_OP_NONE&&!t->view_src){ size_t N=ggml_nbytes(t); std::vector<char>d(N);
    if(t->type==GGML_TYPE_F32){float*q=(float*)d.data();for(size_t i=0;i<N/4;i++)q[i]=rnd();} else if(t->type==GGML_TYPE_F16){auto*q=(ggml_fp16_t*)d.data();for(size_t i=0;i<N/2;i++)q[i]=ggml_fp32_to_fp16(rnd());}
    ggml_backend_tensor_set(t,d.data(),0,N);}
  R=88172645463325252ull; double best=1e9; static int IT=getenv("ITER")?atoi(getenv("ITER")):4; double t0=now(); for(int i=0;i<IT;i++){double t=now(); if(ggml_backend_graph_compute(b,g)!=GGML_STATUS_SUCCESS){printf("fail\n");break;} ggml_backend_synchronize(b); t=now()-t; if(t<best)best=t;}
  double s=0; {size_t N=ggml_nbytes(o); std::vector<float> d(N/4); ggml_backend_tensor_get(o,d.data(),0,N); for(float q:d)s+=q;
   std::string fn="/data/stembench/out/ref-"+n+".bin"; if(cpu&&getenv("BSR_NOFAST")){FILE*w=fopen(fn.c_str(),"wb"); if(w){fwrite(d.data(),1,N,w);fclose(w);}} else {std::vector<float> r(N/4); FILE*w=fopen(fn.c_str(),"rb"); if(w&&fread(r.data(),1,N,w)==N){double e=0,z=0; for(size_t i=0;i<r.size();i++){double q=r[i]-d[i]; e+=q*q; z+=(double)r[i]*r[i];} printf("[err %.1e] ",e/(z+1e-30)); if(e/(z+1e-30)>1e-3&&getenv("SHOW")){for(int i=0;i<6;i++)printf("(%g %g) ",r[i],d[i]); size_t bad=0,first=r.size(); for(size_t i=0;i<r.size();i++)if(fabsf(r[i]-d[i])>.05f*(fabsf(r[i])+.1f)){bad++; if(i<first)first=i;} printf("bad %zu/%zu first %zu\n",bad,r.size(),first);}} if(w)fclose(w);} }
  printf("avg %.1f ",(now()-t0)*1e3/IT); printf("%-16s %8.1f ms  %6.1f GFLOPS  sum %.4g\n",n.c_str(),best*1e3,gflop/best,s); fflush(stdout); ggml_backend_buffer_free(buf); ggml_free(x);};
 const int F=345,B=62; auto F32=GGML_TYPE_F32,F16=GGML_TYPE_F16;
 run("ff_in",2e-9*256*1024*F*B,[&](ggml_context*x){return ggml_mul_mat(x,ggml_new_tensor_2d(x,F16,256,1024),ggml_new_tensor_3d(x,F32,256,F,B));});
 run("ff_out",2e-9*256*1024*F*B,[&](ggml_context*x){return ggml_mul_mat(x,ggml_new_tensor_2d(x,F16,1024,256),ggml_new_tensor_3d(x,F32,1024,F,B));});
 run("band_mlp",2e-9*1024*1024*F,[&](ggml_context*x){return ggml_mul_mat(x,ggml_new_tensor_2d(x,F16,1024,1024),ggml_new_tensor_2d(x,F32,1024,F));});
 for(int m=0;m<2;m++){int T=m?B:F,N=m?F:B; run(m?"attn_freq":"attn_time",4e-9*64*T*T*8*N,[&](ggml_context*x){auto n=[&]{return ggml_new_tensor_4d(x,F32,64,T,8,N);}; return ggml_flash_attn_ext(x,n(),n(),n(),nullptr,1.f/8,0.f,0.f);});
  run(m?"attnmm_freq":"attnmm_time",4e-9*64*T*T*8*N,[&](ggml_context*x){auto n=[&]{return ggml_new_tensor_4d(x,F32,64,T,8,N);}; auto*q=n(),*k=n(); auto*vt=ggml_new_tensor_4d(x,F32,T,64,8,N); return ggml_mul_mat(x,vt,ggml_soft_max_ext(x,ggml_mul_mat(x,k,q),nullptr,1.f/8,0.f));});}
 run("rmsnorm",2e-9*256*F*B,[&](ggml_context*x){return ggml_rms_norm(x,ggml_new_tensor_3d(x,F32,256,F,B),1e-8f);});
 run("gelu",1e-9*1024*F*B,[&](ggml_context*x){return ggml_gelu_erf(x,ggml_new_tensor_3d(x,F32,1024,F,B));});
}

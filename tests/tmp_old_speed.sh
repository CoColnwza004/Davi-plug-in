set -e
mkdir -p old/inc
python3 - <<'PY'
t=open('old/ofx/src/df_gpu_kernels.h').read()
open('old/inc/df_gpu_kernels_msl.inc','w').write('static const char* kDFMetalSource = R"DFMSL('+t+')DFMSL";\n')
s=open('old/tests/gpu_test.cpp').read()
a=s.index('        // speed at UHD:'); b=s.index('        dfMetalTestClose(gpu);')
s=s[:a]+'''
 for (int hd=0; hd<2; hd++) for (int v=0; v<3; v++) { const int UW=hd?1920:3840, UH=hd?1080:2160; const std::vector<float> usrc=makePicture(UW,UH);
  DFPipe P=basePipe(UW,11,1,DF_DISP_REC709_G24); if(v==0){P.grainOn=false;P.halOn=false;} if(v==2){P.bloomOn=true;P.bloomAmt=0.2f;P.halCore=0.4f;}
  DFGpuImages ui=im; ui.W=UW;ui.H=UH;ui.srcRow=ui.dstRow=UW*4;ui.dstW=UW;ui.dstH=UH;ui.winX1=UW;ui.winY1=UH; DFGpuPlan plan; dfGpuPlan(P,cache,ui,plan);
  std::printf("OLD v1.4.2 %d x %d  %6.2f ms/frame  %s\\\\n",UW,UH,oldSpeed(gpu,plan,usrc.data(),UW,UH,12), v==0?"colour only":v==1?"default look":"everything"); }
'''+s[b:]
s=s.replace('static double nowMs()','double oldSpeed(void*,const DFGpuPlan&,const float*,int,int,int);\nstatic double nowMs()',1)
open('old/t.cpp','w').write(s)
m=open('old/ofx/src/df_metal.mm').read()+'''
double oldSpeed(void* c,const DFGpuPlan& p,const float* src,int W,int H,int n){ @autoreleasepool { DFMtlTest* t=(DFMtlTest*)c; size_t b=(size_t)W*H*16;
 id<MTLBuffer> s=[t->dev newBufferWithBytes:src length:b options:MTLResourceStorageModeShared], d=[t->dev newBufferWithLength:b options:MTLResourceStorageModePrivate]; double best=1e30;
 for(int r=0;r<4;r++){ auto t0=std::chrono::steady_clock::now(); for(int f=0;f<n;f++) dfMetalRender(p,(__bridge void*)t->q,(__bridge void*)s,(__bridge void*)d);
  id<MTLCommandBuffer> cb=[t->q commandBuffer]; [cb commit]; [cb waitUntilCompleted]; if(r) best=std::min(best,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count()/n);} return best; } }
'''
open('old/m.mm','w').write(m)
PY
F="-std=c++14 -O2 -Iold/ofx/src -Iold/dctl/DaviFilm -Iold/inc -DDF_LUT_GPU_EMU=1 -DDF_TEST_METAL=1 -w"
clang++ $F -fobjc-arc -c old/m.mm -o old/m.o && clang++ $F -c old/t.cpp -o old/t.o
clang++ old/m.o old/t.o -framework Metal -framework Foundation -o old/t && old/t | grep -E "OLD|copies" || true

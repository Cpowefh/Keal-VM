/* Developer-only independently declared scalar/data ABI; no reimplemented
 * Binder proxy, shared_ptr factory or C++ interface/vtable. The unchanged guest
 * BpComposerClient does EVERY Binder call. std::vector constructors/destructors
 * below are genuine compiler-generated C++, targeting the pinned ORIGINAL
 * system libc++ ABI namespace (__1), NOT Termux/NDK __ndk1. */
#include <__config_site>
#undef _LIBCPP_ABI_NAMESPACE
#define _LIBCPP_ABI_NAMESPACE __1
#include <vector>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <dlfcn.h>
#include <android/binder_status.h>
namespace aidl::android::hardware::graphics::common {enum class Hdr:int32_t{DOLBY_VISION=1,HDR10=2,HLG=3,HDR10_PLUS=4};}
namespace aidl::android::hardware::graphics::composer3 {
enum class DisplayCapability:int32_t{};
enum class PerFrameMetadataKey:int32_t{};
enum class ContentType:int32_t{};
enum class ColorMode:int32_t{NATIVE=0};
enum class RenderIntent:int32_t{COLORIMETRIC=0,ENHANCE=1,TONE_MAP_COLORIMETRIC=2,TONE_MAP_ENHANCE=3};
/* Original scalar/data field offsets are pinned by its exported codec: vector
 * at +0, then floats at +24/+28/+32; no virtual members or shared ownership. */
struct HdrCapabilities {std::vector<common::Hdr> types;float maxLuminance=0,maxAverageLuminance=0,minLuminance=0;};
}
using namespace aidl::android::hardware::graphics::composer3;
static_assert(sizeof(std::vector<int32_t>)==24);
static_assert(sizeof(HdrCapabilities)==40);
extern "C" void color_cpp_return(void*,void*,void*,uintptr_t,uintptr_t,uintptr_t,uintptr_t);
__asm__(".text\n.p2align 2\n.global color_cpp_return\n.type color_cpp_return,%function\ncolor_cpp_return:\nbti c\nmov x16,x0\nmov x8,x1\nmov x0,x2\nmov x1,x3\nmov x2,x4\nmov x3,x5\nmov x4,x6\nbr x16\n");
static AStatus *invoke(void *lib,const char *name,void *object,uintptr_t a=0,uintptr_t b=0,uintptr_t c=0,uintptr_t d=0){void *fn=dlsym(lib,name);assert(fn);AStatus *status=nullptr;color_cpp_return(fn,&status,object,a,b,c,d);assert(status);return status;}
static void ok(AStatus *status){if(!AStatus_isOk(status)){fprintf(stderr,"ORIGINAL_COLOR_PROXY_ERROR exception=%d service=%d status=%d\n",AStatus_getExceptionCode(status),AStatus_getServiceSpecificError(status),AStatus_getStatus(status));}assert(AStatus_isOk(status));AStatus_delete(status);}
static void error(AStatus *status,int code){assert(AStatus_getExceptionCode(status)==EX_SERVICE_SPECIFIC&&AStatus_getServiceSpecificError(status)==code);AStatus_delete(status);}
extern "C" void guest_test_original_color_proxy(void *object,int64_t display){
 void *lib=dlopen("android.hardware.graphics.composer3-V4-ndk.so",RTLD_NOW|RTLD_LOCAL);assert(lib);
 constexpr auto modes_method="_ZN4aidl7android8hardware8graphics9composer316BpComposerClient13getColorModesElPNSt3__16vectorINS3_9ColorModeENS5_9allocatorIS7_EEEE";
 constexpr auto intents_method="_ZN4aidl7android8hardware8graphics9composer316BpComposerClient16getRenderIntentsElNS3_9ColorModeEPNSt3__16vectorINS3_12RenderIntentENS6_9allocatorIS8_EEEE";
 constexpr auto hdr_method="_ZN4aidl7android8hardware8graphics9composer316BpComposerClient18getHdrCapabilitiesElPNS3_15HdrCapabilitiesE";
 constexpr auto set_method="_ZN4aidl7android8hardware8graphics9composer316BpComposerClient12setColorModeElNS3_9ColorModeENS3_12RenderIntentE";
 auto empty=[&](const char *method,auto &values){
  ok(invoke(lib,method,object,display,reinterpret_cast<uintptr_t>(&values)));assert(values.empty());
  error(invoke(lib,method,object,display+999,reinterpret_cast<uintptr_t>(&values)),2);
 };
 std::vector<DisplayCapability> caps(1);std::vector<PerFrameMetadataKey> keys(1);std::vector<ContentType> types(1);
 empty("_ZN4aidl7android8hardware8graphics9composer316BpComposerClient22getDisplayCapabilitiesElPNSt3__16vectorINS3_17DisplayCapabilityENS5_9allocatorIS7_EEEE",caps);
 empty("_ZN4aidl7android8hardware8graphics9composer316BpComposerClient23getPerFrameMetadataKeysElPNSt3__16vectorINS3_19PerFrameMetadataKeyENS5_9allocatorIS7_EEEE",keys);
 empty("_ZN4aidl7android8hardware8graphics9composer316BpComposerClient24getSupportedContentTypesElPNSt3__16vectorINS3_11ContentTypeENS5_9allocatorIS7_EEEE",types);
 puts("COMPOSER_ENUM_OK original_proxy=yes capabilities=0 metadata_keys=0 content_types=0 bad_display_rejected=3 desktop_verified=no");
 unsigned queries=0,sets=0,rejected=0;
 for(unsigned repeat=0;repeat<32;repeat++){
  std::vector<ColorMode> modes;ok(invoke(lib,modes_method,object,display,reinterpret_cast<uintptr_t>(&modes)));queries++;assert(modes.size()==1&&modes[0]==ColorMode::NATIVE);
  std::vector<RenderIntent> intents;ok(invoke(lib,intents_method,object,display,0,reinterpret_cast<uintptr_t>(&intents)));queries++;assert(intents.size()==1&&intents[0]==RenderIntent::COLORIMETRIC);
  HdrCapabilities hdr;ok(invoke(lib,hdr_method,object,display,reinterpret_cast<uintptr_t>(&hdr)));queries++;assert(hdr.types.empty()&&hdr.maxLuminance==0&&hdr.maxAverageLuminance==0&&hdr.minLuminance==0);
  ok(invoke(lib,set_method,object,display,0,0));sets++;
  for(int32_t intent=1;intent<=3;intent++){error(invoke(lib,set_method,object,display,0,intent),8);rejected++;}
  for(int32_t mode:{-22,-1,9,13}){error(invoke(lib,intents_method,object,display,mode,reinterpret_cast<uintptr_t>(&intents)),4);error(invoke(lib,set_method,object,display,mode,0),4);rejected+=2;}
  error(invoke(lib,modes_method,object,display+999,reinterpret_cast<uintptr_t>(&modes)),2);
  error(invoke(lib,hdr_method,object,display+999,reinterpret_cast<uintptr_t>(&hdr)),2);
  error(invoke(lib,intents_method,object,display+999,0,reinterpret_cast<uintptr_t>(&intents)),2);
  error(invoke(lib,set_method,object,display+999,0,0),2);rejected+=4;
 }
 printf("GUEST_COMPOSER_ORIGINAL_COLOR_PROXY_OK cycles=32 queries=%u actual_setColorMode_requests=%u invalid_or_unsupported_requests=%u original_generated_Bp_methods=yes real_CXX_vector_lifetimes=yes original_system_libcxx_ABI=__1 color_modes=NATIVE legacy_intent=COLORIMETRIC HDR_types=0 invalid_driver_errno_not_exposed=yes extra_intents=UNSUPPORTED no_tone_map_or_wide_gamut_claim=yes registry=no desktop_verified=no\n",queries,sets,rejected);
 dlclose(lib);
}

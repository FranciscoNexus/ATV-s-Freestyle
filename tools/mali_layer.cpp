// Camada do Vulkan que esconde da DXVK o que falta nas GPUs Mali (Mali-G615; MALI_G52=1 esconde mais) e avisa (MALI-ERRO) se algo escondido for usado.
// g++ -shared -fPIC -O1 mali_layer.cpp -o libmali.so ; usar com mali_layer.json em VK_ADD_LAYER_PATH e VK_INSTANCE_LAYERS=VK_LAYER_TESTE_mali
// imita uma Mali (Valhall, driver r44 a r49) por cima do llvmpipe
#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <vector>
#define EX extern "C" __attribute__((visibility("default")))
static PFN_vkGetInstanceProcAddr gi; static PFN_vkGetDeviceProcAddr gd; static VkInstance I;
static bool old(){static bool o=getenv("MALI_G52")!=0;return o;}
static void err(const char*m){fprintf(stderr,"MALI-ERRO: %s\n",m);}
static void cut(VkPhysicalDeviceFeatures&f){f.fillModeNonSolid=f.shaderClipDistance=f.shaderCullDistance=f.vertexPipelineStoresAndAtomics=f.textureCompressionBC=f.multiViewport=f.pipelineStatisticsQuery=f.wideLines=0; if(old())f.depthClamp=f.multiDrawIndirect=f.dualSrcBlend=0;}
static const char*hid[]={"VK_EXT_robustness2","VK_KHR_robustness2","VK_EXT_graphics_pipeline_library","VK_EXT_attachment_feedback_loop_layout","VK_EXT_non_seamless_cube_map","VK_EXT_depth_bias_control","VK_EXT_depth_clip_enable","VK_EXT_multi_draw"};
static bool H(const char*n){for(auto h:hid)if(!strcmp(h,n))return 1;return 0;}
static VKAPI_ATTR void VKAPI_CALL F1(VkPhysicalDevice p,VkPhysicalDeviceFeatures*f){((PFN_vkGetPhysicalDeviceFeatures)gi(I,"vkGetPhysicalDeviceFeatures"))(p,f);cut(*f);}
static VKAPI_ATTR void VKAPI_CALL F2(VkPhysicalDevice p,VkPhysicalDeviceFeatures2*f){((PFN_vkGetPhysicalDeviceFeatures2)gi(I,"vkGetPhysicalDeviceFeatures2"))(p,f);cut(f->features);}
static VKAPI_ATTR VkResult VKAPI_CALL EE(VkPhysicalDevice p,const char*l,uint32_t*n,VkExtensionProperties*o){auto f=(PFN_vkEnumerateDeviceExtensionProperties)gi(I,"vkEnumerateDeviceExtensionProperties");uint32_t c=0;f(p,l,&c,0);std::vector<VkExtensionProperties>v(c),r;f(p,l,&c,v.data());for(auto&e:v)if(!H(e.extensionName))r.push_back(e);if(o){uint32_t k=*n<r.size()?*n:r.size();memcpy(o,r.data(),k*sizeof*o);*n=k;return k<r.size()?VK_INCOMPLETE:VK_SUCCESS;}*n=r.size();return VK_SUCCESS;}
static bool bc(VkFormat f){return f>=VK_FORMAT_BC1_RGB_UNORM_BLOCK&&f<=VK_FORMAT_BC7_SRGB_BLOCK;}
static VKAPI_ATTR void VKAPI_CALL P1(VkPhysicalDevice p,VkFormat f,VkFormatProperties*o){((PFN_vkGetPhysicalDeviceFormatProperties)gi(I,"vkGetPhysicalDeviceFormatProperties"))(p,f,o);if(bc(f))*o={};}
static VKAPI_ATTR void VKAPI_CALL P2(VkPhysicalDevice p,VkFormat f,VkFormatProperties2*o){((PFN_vkGetPhysicalDeviceFormatProperties2)gi(I,"vkGetPhysicalDeviceFormatProperties2"))(p,f,o);if(bc(f)){o->formatProperties={};for(auto*q=(VkBaseOutStructure*)o->pNext;q;q=q->pNext)if(q->sType==VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3){auto*z=(VkFormatProperties3*)q;z->linearTilingFeatures=z->optimalTilingFeatures=z->bufferFeatures=0;}}}
static VKAPI_ATTR VkResult VKAPI_CALL IP(VkPhysicalDevice p,const VkPhysicalDeviceImageFormatInfo2*i,VkImageFormatProperties2*o){if(bc(i->format))return VK_ERROR_FORMAT_NOT_SUPPORTED;return((PFN_vkGetPhysicalDeviceImageFormatProperties2)gi(I,"vkGetPhysicalDeviceImageFormatProperties2"))(p,i,o);}
static VKAPI_ATTR VkResult VKAPI_CALL SM(VkDevice d,const VkShaderModuleCreateInfo*c,const VkAllocationCallbacks*a,VkShaderModule*m){for(size_t i=5;i<c->codeSize/4;){uint32_t w=c->pCode[i];if((w&0xffff)==17&&(c->pCode[i+1]==32||c->pCode[i+1]==33))err("shader com ClipDistance");if((w&0xffff)==54)break;i+=w>>16;}return((PFN_vkCreateShaderModule)gd(d,"vkCreateShaderModule"))(d,c,a,m);}
static VKAPI_ATTR VkResult VKAPI_CALL IM(VkDevice d,const VkImageCreateInfo*c,const VkAllocationCallbacks*a,VkImage*m){if(bc(c->format)){err("imagem BC");return VK_ERROR_FORMAT_NOT_SUPPORTED;}return((PFN_vkCreateImage)gd(d,"vkCreateImage"))(d,c,a,m);}
static VKAPI_ATTR void VKAPI_CALL UD(VkDevice d,uint32_t n,const VkWriteDescriptorSet*w,uint32_t k,const VkCopyDescriptorSet*c){for(uint32_t i=0;i<n;i++)for(uint32_t j=0;j<w[i].descriptorCount;j++){int t=w[i].descriptorType;if((t>=1&&t<=3&&!w[i].pImageInfo[j].imageView)||(t>=6&&t<=9&&!w[i].pBufferInfo[j].buffer)||((t==4||t==5)&&!w[i].pTexelBufferView[j]))err("descritor vazio");}((PFN_vkUpdateDescriptorSets)gd(d,"vkUpdateDescriptorSets"))(d,n,w,k,c);}
static VKAPI_ATTR void VKAPI_CALL VB(VkCommandBuffer d,uint32_t f,uint32_t n,const VkBuffer*b,const VkDeviceSize*o,const VkDeviceSize*s,const VkDeviceSize*t);
static PFN_vkCmdBindVertexBuffers2 vb;
static void VKAPI_CALL VB(VkCommandBuffer d,uint32_t f,uint32_t n,const VkBuffer*b,const VkDeviceSize*o,const VkDeviceSize*s,const VkDeviceSize*t){for(uint32_t i=0;i<n;i++)if(!b[i])err("vertices vazios");vb(d,f,n,b,o,s,t);}
static VKAPI_ATTR VkResult VKAPI_CALL CI(const VkInstanceCreateInfo*c,const VkAllocationCallbacks*a,VkInstance*o){auto*l=(VkLayerInstanceCreateInfo*)c->pNext;while(!(l->sType==VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO&&l->function==VK_LAYER_LINK_INFO))l=(VkLayerInstanceCreateInfo*)l->pNext;gi=l->u.pLayerInfo->pfnNextGetInstanceProcAddr;l->u.pLayerInfo=l->u.pLayerInfo->pNext;auto r=((PFN_vkCreateInstance)gi(0,"vkCreateInstance"))(c,a,o);I=*o;return r;}
static VKAPI_ATTR VkResult VKAPI_CALL CD(VkPhysicalDevice p,const VkDeviceCreateInfo*c,const VkAllocationCallbacks*a,VkDevice*o){
 for(uint32_t i=0;i<c->enabledExtensionCount;i++)if(H(c->ppEnabledExtensionNames[i])){err(c->ppEnabledExtensionNames[i]);return VK_ERROR_EXTENSION_NOT_PRESENT;}
 const VkPhysicalDeviceFeatures*f=c->pEnabledFeatures;VkLayerDeviceCreateInfo*l=0;for(auto*q=(VkBaseInStructure*)c->pNext;q;q=(VkBaseInStructure*)q->pNext){if(q->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2)f=&((VkPhysicalDeviceFeatures2*)q)->features;auto*z=(VkLayerDeviceCreateInfo*)q;if(q->sType==VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO&&z->function==VK_LAYER_LINK_INFO)l=z;}
 if(f){auto g=*f;cut(g);if(memcmp(&g,f,sizeof g)){err("recurso que nao existe foi ligado");return VK_ERROR_FEATURE_NOT_PRESENT;}}
 auto n=l->u.pLayerInfo->pfnNextGetInstanceProcAddr;gd=l->u.pLayerInfo->pfnNextGetDeviceProcAddr;l->u.pLayerInfo=l->u.pLayerInfo->pNext;auto r=((PFN_vkCreateDevice)n(I,"vkCreateDevice"))(p,c,a,o);if(!r)vb=(PFN_vkCmdBindVertexBuffers2)gd(*o,"vkCmdBindVertexBuffers2");return r;}
EX PFN_vkVoidFunction VKAPI_CALL maliGDPA(VkDevice d,const char*n);
static PFN_vkVoidFunction own(const char*n){
#define M(s,f) if(!strcmp(n,s))return(PFN_vkVoidFunction)f;
M("vkCreateShaderModule",SM)M("vkCreateImage",IM)M("vkUpdateDescriptorSets",UD)M("vkCmdBindVertexBuffers2",VB)M("vkGetDeviceProcAddr",maliGDPA)return 0;}
EX PFN_vkVoidFunction VKAPI_CALL maliGDPA(VkDevice d,const char*n){auto f=own(n);return f?f:gd(d,n);}
EX PFN_vkVoidFunction VKAPI_CALL maliGIPA(VkInstance i,const char*n){M("vkCreateInstance",CI)M("vkCreateDevice",CD)M("vkGetInstanceProcAddr",maliGIPA)M("vkGetPhysicalDeviceFeatures",F1)M("vkGetPhysicalDeviceFeatures2",F2)M("vkGetPhysicalDeviceFeatures2KHR",F2)M("vkEnumerateDeviceExtensionProperties",EE)M("vkGetPhysicalDeviceFormatProperties",P1)M("vkGetPhysicalDeviceFormatProperties2",P2)M("vkGetPhysicalDeviceFormatProperties2KHR",P2)M("vkGetPhysicalDeviceImageFormatProperties2",IP)M("vkGetPhysicalDeviceImageFormatProperties2KHR",IP)auto f=own(n);return f?f:gi?gi(i,n):0;}
EX VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface*v){v->loaderLayerInterfaceVersion=2;v->pfnGetInstanceProcAddr=maliGIPA;v->pfnGetDeviceProcAddr=maliGDPA;v->pfnGetPhysicalDeviceProcAddr=0;return VK_SUCCESS;}

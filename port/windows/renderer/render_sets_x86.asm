; written by tools/windowsrender.py from render-sets.txt (#4688): the functions both renderer sets of the
; Windows exes define, dispatched: each a jump through its slot of PortRenderSetSlots, which holds the D3D9
; set's until render_sets.cpp's PortRenderSetSelect copies another set's row in
.686
.model flat
option casemap:none

EXTERN ??0d3d9_CCustomBuildingDNPipeline@@QAE@XZ:PROC
EXTERN ??0d3d9_CCustomBuildingPipeline@@QAE@XZ:PROC
EXTERN ??0d3d9_CCustomCarEnvMapPipeline@@QAE@XZ:PROC
EXTERN ??1d3d9_CCustomBuildingDNPipeline@@QAE@XZ:PROC
EXTERN ??1d3d9_CCustomBuildingPipeline@@QAE@XZ:PROC
EXTERN ??1d3d9_CCustomCarEnvMapPipeline@@QAE@XZ:PROC
EXTERN ?AllocEnvMapPipeAtomicData@d3d9_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z:PROC
EXTERN ?d3d9_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?d3d9_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z:PROC
EXTERN ?CreateCustomD3D9ObjPipe@d3d9_CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@d3d9_CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@d3d9_CCustomBuildingPipeline@@CAPAURxPipeline@@XZ:PROC
EXTERN ?CreatePipe@d3d9_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@d3d9_CCustomBuildingPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@d3d9_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?CustomPipeAtomicSetup@d3d9_CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@d3d9_CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@d3d9_CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z:PROC
EXTERN ?CustomPipeMaterialSetup@d3d9_CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@d3d9_CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@d3d9_CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z:PROC
EXTERN ?CustomPipeRenderCB@d3d9_CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@d3d9_CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@d3d9_CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z:PROC
EXTERN ?d3d9_D3DPoolsClear@@YAXXZ:PROC
EXTERN ?d3d9_D3DPoolsInitialise@@YAXXZ:PROC
EXTERN ?d3d9_D3DPoolsReleaseIndexBuffers@@YAXH@Z:PROC
EXTERN ?d3d9_D3DPoolsReleaseTextures@@YAXH@Z:PROC
EXTERN ?d3d9_D3DPoolsSetEnabled@@YAXH@Z:PROC
EXTERN ?d3d9_D3DPoolsShutdown@@YAXXZ:PROC
EXTERN ?DestroyPipe@d3d9_CCustomBuildingDNPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@d3d9_CCustomBuildingPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@d3d9_CCustomCarEnvMapPipeline@@SAXXZ:PROC
EXTERN ?DuplicateCustomEnvMapPipeMaterialData@d3d9_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z:PROC
EXTERN ?ExtraVertColourPluginAttach@d3d9_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?d3d9_GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z:PROC
EXTERN ?GetExtraVertColourPtr@d3d9_CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z:PROC
EXTERN ?GetFxEnvScaleX@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?RegisterPlugin@d3d9_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?d3d9_RenderHorizon@CClouds@@SAXXZ:PROC
EXTERN ?SetCustomEnvMapPipeAtomicDataDefaults@d3d9_CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z:PROC
EXTERN ?SetCustomEnvMapPipeMaterialDataDefaults@d3d9_CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?SetFxEnvScale@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTransScl@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?d3d9_UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z:PROC
EXTERN ?d3d9_UpdateDNWorkingIndex@@YAXI@Z:PROC
EXTERN ?UsesThisPipeline@d3d9_CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z:PROC
EXTERN ?d3d9_nvc@@YAXPAURpAtomic@@H@Z:PROC
EXTERN ?d3d9_nvcClump@@YAXPAURpClump@@H@Z:PROC
EXTERN ?pluginEnvAtmConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvAtmCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z:PROC
EXTERN ?pluginEnvAtmDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z:PROC
EXTERN ?pluginEnvMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPBXHH@Z:PROC
EXTERN ?pluginEnvMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z:PROC
EXTERN ?pluginExtraVertColourConstructorCB@d3d9_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginExtraVertColourDestructorCB@d3d9_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamGetSizeCB@d3d9_CCustomBuildingDNPipeline@@CAHPBXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamReadCB@d3d9_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamWriteCB@d3d9_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z:PROC
EXTERN ?pluginSpecMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginSpecMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z:PROC
EXTERN ?pluginSpecMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPBXHH@Z:PROC
EXTERN ?pluginSpecMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z:PROC
EXTERN _d3d9_RpAnisotGetMaxSupportedMaxAnisotropy:PROC
EXTERN _d3d9_RpAnisotPluginAttach:PROC
EXTERN _d3d9_RpAnisotTextureGetMaxAnisotropy:PROC
EXTERN _d3d9_RpAnisotTextureSetMaxAnisotropy:PROC
EXTERN _d3d9_RwD3D9ChangeMultiSamplingLevels:PROC
EXTERN _d3d9_RwD3D9ChangeVideoMode:PROC
EXTERN _d3d9_RwD3D9DeviceSupportsDXTTexture:PROC
EXTERN _d3d9_RwD3D9EngineGetMaxMultiSamplingLevels:PROC
EXTERN _d3d9_RwD3D9EngineSetMultiSamplingLevels:PROC
EXTERN _d3d9_RwD3D9EngineSetRefreshRate:PROC
EXTERN _d3d9_RwD3D9GetCurrentD3DDevice:PROC
EXTERN _d3d9_RwD3D9SetRenderState:PROC
EXTERN _d3d9_RwD3D9SetStencilClear:PROC
EXTERN _d3d9_RxNodeDefinitionGetD3D9AtomicAllInOne:PROC
EXTERN _d3d9_RxNodeDefinitionGetD3D9ImmInstance:PROC
EXTERN _d3d9_RxNodeDefinitionGetD3D9SubmitNoLight:PROC
EXTERN _d3d9_RxNodeDefinitionGetD3D9WorldSectorAllInOne:PROC
EXTERN _d3d9__rpD3D9LightPluginAttach:PROC
EXTERN _d3d9__rpD3D9VertexShaderCacheOpen:PROC
EXTERN _d3d9__rpD3D9VertexShaderCachePurge:PROC
EXTERN _d3d9__rpGeometryNativeRead:PROC
EXTERN _d3d9__rpGeometryNativeSize:PROC
EXTERN _d3d9__rpGeometryNativeWrite:PROC
EXTERN _d3d9__rpMatFXPipelineAtomicSetup:PROC
EXTERN _d3d9__rpMatFXPipelineWorldSectorSetup:PROC
EXTERN _d3d9__rpMatFXPipelinesCreate:PROC
EXTERN _d3d9__rpMatFXPipelinesDestroy:PROC
EXTERN _d3d9__rpMatFXSetupBumpMapTexture:PROC
EXTERN _d3d9__rpMatFXSetupDualRenderState:PROC
EXTERN _d3d9__rpSkinD3D9CreatePlainPipe:PROC
EXTERN _d3d9__rpSkinDeinitialize:PROC
EXTERN _d3d9__rpSkinGeometryNativeRead:PROC
EXTERN _d3d9__rpSkinGeometryNativeSize:PROC
EXTERN _d3d9__rpSkinGeometryNativeWrite:PROC
EXTERN _d3d9__rpSkinInitialize:PROC
EXTERN _d3d9__rpSkinPipelinesDestroy:PROC
EXTERN _d3d9__rpWorldSectorNativeRead:PROC
EXTERN _d3d9__rpWorldSectorNativeSize:PROC
EXTERN _d3d9__rpWorldSectorNativeWrite:PROC
EXTERN _d3d9__rwD3D9DeviceGetRestoreCallback:PROC
EXTERN _d3d9__rwD3D9DeviceSetRestoreCallback:PROC
EXTERN _d3d9__rwD3D9Im3DRenderClose:PROC
EXTERN _d3d9__rwD3D9Im3DRenderOpen:PROC
EXTERN _d3d9__rwD3D9LightsClose:PROC
EXTERN _d3d9__rwD3D9LightsOpen:PROC
EXTERN _d3d9__rwDeviceGetHandle:PROC
EXTERN _d3d9__rwDeviceRegisterPlugin:PROC
EXTERN ??0mbr_CCustomBuildingDNPipeline@@QAE@XZ:PROC
EXTERN ??0mbr_CCustomBuildingPipeline@@QAE@XZ:PROC
EXTERN ??0mbr_CCustomCarEnvMapPipeline@@QAE@XZ:PROC
EXTERN ??1mbr_CCustomBuildingDNPipeline@@QAE@XZ:PROC
EXTERN ??1mbr_CCustomBuildingPipeline@@QAE@XZ:PROC
EXTERN ??1mbr_CCustomCarEnvMapPipeline@@QAE@XZ:PROC
EXTERN ?AllocEnvMapPipeAtomicData@mbr_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z:PROC
EXTERN ?mbr_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?mbr_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z:PROC
EXTERN ?CreateCustomD3D9ObjPipe@mbr_CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@mbr_CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@mbr_CCustomBuildingPipeline@@CAPAURxPipeline@@XZ:PROC
EXTERN ?CreatePipe@mbr_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@mbr_CCustomBuildingPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@mbr_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?CustomPipeAtomicSetup@mbr_CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@mbr_CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@mbr_CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z:PROC
EXTERN ?CustomPipeMaterialSetup@mbr_CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@mbr_CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@mbr_CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z:PROC
EXTERN ?CustomPipeRenderCB@mbr_CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@mbr_CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@mbr_CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z:PROC
EXTERN ?mbr_D3DPoolsClear@@YAXXZ:PROC
EXTERN ?mbr_D3DPoolsInitialise@@YAXXZ:PROC
EXTERN ?mbr_D3DPoolsReleaseIndexBuffers@@YAXH@Z:PROC
EXTERN ?mbr_D3DPoolsReleaseTextures@@YAXH@Z:PROC
EXTERN ?mbr_D3DPoolsSetEnabled@@YAXH@Z:PROC
EXTERN ?mbr_D3DPoolsShutdown@@YAXXZ:PROC
EXTERN ?DestroyPipe@mbr_CCustomBuildingDNPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@mbr_CCustomBuildingPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@mbr_CCustomCarEnvMapPipeline@@SAXXZ:PROC
EXTERN ?DuplicateCustomEnvMapPipeMaterialData@mbr_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z:PROC
EXTERN ?ExtraVertColourPluginAttach@mbr_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?mbr_GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z:PROC
EXTERN ?GetExtraVertColourPtr@mbr_CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z:PROC
EXTERN ?GetFxEnvScaleX@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z:PROC
EXTERN ?RegisterPlugin@mbr_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?mbr_RenderHorizon@CClouds@@SAXXZ:PROC
EXTERN ?SetCustomEnvMapPipeAtomicDataDefaults@mbr_CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z:PROC
EXTERN ?SetCustomEnvMapPipeMaterialDataDefaults@mbr_CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?SetFxEnvScale@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTransScl@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z:PROC
EXTERN ?SetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z:PROC
EXTERN ?mbr_UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z:PROC
EXTERN ?mbr_UpdateDNWorkingIndex@@YAXI@Z:PROC
EXTERN ?UsesThisPipeline@mbr_CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z:PROC
EXTERN ?mbr_nvc@@YAXPAURpAtomic@@H@Z:PROC
EXTERN ?mbr_nvcClump@@YAXPAURpClump@@H@Z:PROC
EXTERN ?pluginEnvAtmConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvAtmCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z:PROC
EXTERN ?pluginEnvAtmDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z:PROC
EXTERN ?pluginEnvMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPBXHH@Z:PROC
EXTERN ?pluginEnvMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z:PROC
EXTERN ?pluginExtraVertColourConstructorCB@mbr_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginExtraVertColourDestructorCB@mbr_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamGetSizeCB@mbr_CCustomBuildingDNPipeline@@CAHPBXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamReadCB@mbr_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamWriteCB@mbr_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z:PROC
EXTERN ?pluginSpecMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginSpecMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z:PROC
EXTERN ?pluginSpecMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPBXHH@Z:PROC
EXTERN ?pluginSpecMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z:PROC
EXTERN _mbr_RpAnisotGetMaxSupportedMaxAnisotropy:PROC
EXTERN _mbr_RpAnisotPluginAttach:PROC
EXTERN _mbr_RpAnisotTextureGetMaxAnisotropy:PROC
EXTERN _mbr_RpAnisotTextureSetMaxAnisotropy:PROC
EXTERN _mbr_RwD3D9ChangeMultiSamplingLevels:PROC
EXTERN _mbr_RwD3D9ChangeVideoMode:PROC
EXTERN _mbr_RwD3D9DeviceSupportsDXTTexture:PROC
EXTERN _mbr_RwD3D9EngineGetMaxMultiSamplingLevels:PROC
EXTERN _mbr_RwD3D9EngineSetMultiSamplingLevels:PROC
EXTERN _mbr_RwD3D9EngineSetRefreshRate:PROC
EXTERN _mbr_RwD3D9GetCurrentD3DDevice:PROC
EXTERN _mbr_RwD3D9SetRenderState:PROC
EXTERN _mbr_RwD3D9SetStencilClear:PROC
EXTERN _mbr_RxNodeDefinitionGetD3D9AtomicAllInOne:PROC
EXTERN _mbr_RxNodeDefinitionGetD3D9ImmInstance:PROC
EXTERN _mbr_RxNodeDefinitionGetD3D9SubmitNoLight:PROC
EXTERN _mbr_RxNodeDefinitionGetD3D9WorldSectorAllInOne:PROC
EXTERN _mbr__rpD3D9LightPluginAttach:PROC
EXTERN _mbr__rpD3D9VertexShaderCacheOpen:PROC
EXTERN _mbr__rpD3D9VertexShaderCachePurge:PROC
EXTERN _mbr__rpGeometryNativeRead:PROC
EXTERN _mbr__rpGeometryNativeSize:PROC
EXTERN _mbr__rpGeometryNativeWrite:PROC
EXTERN _mbr__rpMatFXPipelineAtomicSetup:PROC
EXTERN _mbr__rpMatFXPipelineWorldSectorSetup:PROC
EXTERN _mbr__rpMatFXPipelinesCreate:PROC
EXTERN _mbr__rpMatFXPipelinesDestroy:PROC
EXTERN _mbr__rpMatFXSetupBumpMapTexture:PROC
EXTERN _mbr__rpMatFXSetupDualRenderState:PROC
EXTERN _mbr__rpSkinD3D9CreatePlainPipe:PROC
EXTERN _mbr__rpSkinDeinitialize:PROC
EXTERN _mbr__rpSkinGeometryNativeRead:PROC
EXTERN _mbr__rpSkinGeometryNativeSize:PROC
EXTERN _mbr__rpSkinGeometryNativeWrite:PROC
EXTERN _mbr__rpSkinInitialize:PROC
EXTERN _mbr__rpSkinPipelinesDestroy:PROC
EXTERN _mbr__rpWorldSectorNativeRead:PROC
EXTERN _mbr__rpWorldSectorNativeSize:PROC
EXTERN _mbr__rpWorldSectorNativeWrite:PROC
EXTERN _mbr__rwD3D9DeviceGetRestoreCallback:PROC
EXTERN _mbr__rwD3D9DeviceSetRestoreCallback:PROC
EXTERN _mbr__rwD3D9Im3DRenderClose:PROC
EXTERN _mbr__rwD3D9Im3DRenderOpen:PROC
EXTERN _mbr__rwD3D9LightsClose:PROC
EXTERN _mbr__rwD3D9LightsOpen:PROC
EXTERN _mbr__rwDeviceGetHandle:PROC
EXTERN _mbr__rwDeviceRegisterPlugin:PROC
PUBLIC ??0CCustomBuildingDNPipeline@@QAE@XZ
PUBLIC ??0CCustomBuildingPipeline@@QAE@XZ
PUBLIC ??0CCustomCarEnvMapPipeline@@QAE@XZ
PUBLIC ??1CCustomBuildingDNPipeline@@QAE@XZ
PUBLIC ??1CCustomBuildingPipeline@@QAE@XZ
PUBLIC ??1CCustomCarEnvMapPipeline@@QAE@XZ
PUBLIC ?AllocEnvMapPipeAtomicData@CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z
PUBLIC ?CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z
PUBLIC ?CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z
PUBLIC ?CreateCustomD3D9ObjPipe@CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ
PUBLIC ?CreateCustomObjPipe@CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ
PUBLIC ?CreateCustomObjPipe@CCustomBuildingPipeline@@CAPAURxPipeline@@XZ
PUBLIC ?CreatePipe@CCustomBuildingDNPipeline@@SAHXZ
PUBLIC ?CreatePipe@CCustomBuildingPipeline@@SAHXZ
PUBLIC ?CreatePipe@CCustomCarEnvMapPipeline@@SAHXZ
PUBLIC ?CustomPipeAtomicSetup@CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z
PUBLIC ?CustomPipeAtomicSetup@CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z
PUBLIC ?CustomPipeAtomicSetup@CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z
PUBLIC ?CustomPipeMaterialSetup@CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
PUBLIC ?CustomPipeMaterialSetup@CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
PUBLIC ?CustomPipeMaterialSetup@CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
PUBLIC ?CustomPipeRenderCB@CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z
PUBLIC ?CustomPipeRenderCB@CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z
PUBLIC ?CustomPipeRenderCB@CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z
PUBLIC ?D3DPoolsClear@@YAXXZ
PUBLIC ?D3DPoolsInitialise@@YAXXZ
PUBLIC ?D3DPoolsReleaseIndexBuffers@@YAXH@Z
PUBLIC ?D3DPoolsReleaseTextures@@YAXH@Z
PUBLIC ?D3DPoolsSetEnabled@@YAXH@Z
PUBLIC ?D3DPoolsShutdown@@YAXXZ
PUBLIC ?DestroyPipe@CCustomBuildingDNPipeline@@SAXXZ
PUBLIC ?DestroyPipe@CCustomBuildingPipeline@@SAXXZ
PUBLIC ?DestroyPipe@CCustomCarEnvMapPipeline@@SAXXZ
PUBLIC ?DuplicateCustomEnvMapPipeMaterialData@CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z
PUBLIC ?ExtraVertColourPluginAttach@CCustomBuildingDNPipeline@@SAHXZ
PUBLIC ?GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z
PUBLIC ?GetExtraVertColourPtr@CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z
PUBLIC ?GetFxEnvScaleX@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleX@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleX@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleY@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleY@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleY@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvShininess@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvShininess@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvShininess@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvTexture@CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
PUBLIC ?GetFxEnvTexture@CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
PUBLIC ?GetFxEnvTexture@CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclX@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclX@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclX@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclY@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclY@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclY@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
PUBLIC ?GetFxSpecTexture@CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
PUBLIC ?RegisterPlugin@CCustomCarEnvMapPipeline@@SAHXZ
PUBLIC ?RenderHorizon@CClouds@@SAXXZ
PUBLIC ?SetCustomEnvMapPipeAtomicDataDefaults@CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z
PUBLIC ?SetCustomEnvMapPipeMaterialDataDefaults@CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z
PUBLIC ?SetFxEnvScale@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvScale@CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvScale@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvShininess@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z
PUBLIC ?SetFxEnvShininess@CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z
PUBLIC ?SetFxEnvShininess@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
PUBLIC ?SetFxEnvTexture@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
PUBLIC ?SetFxEnvTexture@CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
PUBLIC ?SetFxEnvTexture@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
PUBLIC ?SetFxEnvTransScl@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvTransScl@CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvTransScl@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
PUBLIC ?SetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
PUBLIC ?SetFxSpecTexture@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
PUBLIC ?UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z
PUBLIC ?UpdateDNWorkingIndex@@YAXI@Z
PUBLIC ?UsesThisPipeline@CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z
PUBLIC ?nvc@@YAXPAURpAtomic@@H@Z
PUBLIC ?nvcClump@@YAXPAURpClump@@H@Z
PUBLIC ?pluginEnvAtmConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginEnvAtmCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
PUBLIC ?pluginEnvAtmDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginEnvMatConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginEnvMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
PUBLIC ?pluginEnvMatDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginEnvMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPBXHH@Z
PUBLIC ?pluginEnvMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
PUBLIC ?pluginEnvMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
PUBLIC ?pluginExtraVertColourConstructorCB@CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginExtraVertColourDestructorCB@CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginExtraVertColourStreamGetSizeCB@CCustomBuildingDNPipeline@@CAHPBXHH@Z
PUBLIC ?pluginExtraVertColourStreamReadCB@CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
PUBLIC ?pluginExtraVertColourStreamWriteCB@CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
PUBLIC ?pluginSpecMatConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginSpecMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
PUBLIC ?pluginSpecMatDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
PUBLIC ?pluginSpecMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPBXHH@Z
PUBLIC ?pluginSpecMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
PUBLIC ?pluginSpecMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
PUBLIC _RpAnisotGetMaxSupportedMaxAnisotropy
PUBLIC _RpAnisotPluginAttach
PUBLIC _RpAnisotTextureGetMaxAnisotropy
PUBLIC _RpAnisotTextureSetMaxAnisotropy
PUBLIC _RwD3D9ChangeMultiSamplingLevels
PUBLIC _RwD3D9ChangeVideoMode
PUBLIC _RwD3D9DeviceSupportsDXTTexture
PUBLIC _RwD3D9EngineGetMaxMultiSamplingLevels
PUBLIC _RwD3D9EngineSetMultiSamplingLevels
PUBLIC _RwD3D9EngineSetRefreshRate
PUBLIC _RwD3D9GetCurrentD3DDevice
PUBLIC _RwD3D9SetRenderState
PUBLIC _RwD3D9SetStencilClear
PUBLIC _RxNodeDefinitionGetD3D9AtomicAllInOne
PUBLIC _RxNodeDefinitionGetD3D9ImmInstance
PUBLIC _RxNodeDefinitionGetD3D9SubmitNoLight
PUBLIC _RxNodeDefinitionGetD3D9WorldSectorAllInOne
PUBLIC __rpD3D9LightPluginAttach
PUBLIC __rpD3D9VertexShaderCacheOpen
PUBLIC __rpD3D9VertexShaderCachePurge
PUBLIC __rpGeometryNativeRead
PUBLIC __rpGeometryNativeSize
PUBLIC __rpGeometryNativeWrite
PUBLIC __rpMatFXPipelineAtomicSetup
PUBLIC __rpMatFXPipelineWorldSectorSetup
PUBLIC __rpMatFXPipelinesCreate
PUBLIC __rpMatFXPipelinesDestroy
PUBLIC __rpMatFXSetupBumpMapTexture
PUBLIC __rpMatFXSetupDualRenderState
PUBLIC __rpSkinD3D9CreatePlainPipe
PUBLIC __rpSkinDeinitialize
PUBLIC __rpSkinGeometryNativeRead
PUBLIC __rpSkinGeometryNativeSize
PUBLIC __rpSkinGeometryNativeWrite
PUBLIC __rpSkinInitialize
PUBLIC __rpSkinPipelinesDestroy
PUBLIC __rpWorldSectorNativeRead
PUBLIC __rpWorldSectorNativeSize
PUBLIC __rpWorldSectorNativeWrite
PUBLIC __rwD3D9DeviceGetRestoreCallback
PUBLIC __rwD3D9DeviceSetRestoreCallback
PUBLIC __rwD3D9Im3DRenderClose
PUBLIC __rwD3D9Im3DRenderOpen
PUBLIC __rwD3D9LightsClose
PUBLIC __rwD3D9LightsOpen
PUBLIC __rwDeviceGetHandle
PUBLIC __rwDeviceRegisterPlugin
PUBLIC _PortRenderSetSlots
PUBLIC _PortRenderSet_d3d9
PUBLIC _PortRenderSet_mbr

.data
ALIGN 16
_PortRenderSetSlots LABEL dword
	dd ??0d3d9_CCustomBuildingDNPipeline@@QAE@XZ
	dd ??0d3d9_CCustomBuildingPipeline@@QAE@XZ
	dd ??0d3d9_CCustomCarEnvMapPipeline@@QAE@XZ
	dd ??1d3d9_CCustomBuildingDNPipeline@@QAE@XZ
	dd ??1d3d9_CCustomBuildingPipeline@@QAE@XZ
	dd ??1d3d9_CCustomCarEnvMapPipeline@@QAE@XZ
	dd ?AllocEnvMapPipeAtomicData@d3d9_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z
	dd ?d3d9_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z
	dd ?d3d9_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z
	dd ?CreateCustomD3D9ObjPipe@d3d9_CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ
	dd ?CreateCustomObjPipe@d3d9_CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ
	dd ?CreateCustomObjPipe@d3d9_CCustomBuildingPipeline@@CAPAURxPipeline@@XZ
	dd ?CreatePipe@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dd ?CreatePipe@d3d9_CCustomBuildingPipeline@@SAHXZ
	dd ?CreatePipe@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dd ?CustomPipeAtomicSetup@d3d9_CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeAtomicSetup@d3d9_CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeAtomicSetup@d3d9_CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeMaterialSetup@d3d9_CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeMaterialSetup@d3d9_CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeMaterialSetup@d3d9_CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeRenderCB@d3d9_CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?CustomPipeRenderCB@d3d9_CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?CustomPipeRenderCB@d3d9_CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?d3d9_D3DPoolsClear@@YAXXZ
	dd ?d3d9_D3DPoolsInitialise@@YAXXZ
	dd ?d3d9_D3DPoolsReleaseIndexBuffers@@YAXH@Z
	dd ?d3d9_D3DPoolsReleaseTextures@@YAXH@Z
	dd ?d3d9_D3DPoolsSetEnabled@@YAXH@Z
	dd ?d3d9_D3DPoolsShutdown@@YAXXZ
	dd ?DestroyPipe@d3d9_CCustomBuildingDNPipeline@@SAXXZ
	dd ?DestroyPipe@d3d9_CCustomBuildingPipeline@@SAXXZ
	dd ?DestroyPipe@d3d9_CCustomCarEnvMapPipeline@@SAXXZ
	dd ?DuplicateCustomEnvMapPipeMaterialData@d3d9_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z
	dd ?ExtraVertColourPluginAttach@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dd ?d3d9_GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z
	dd ?GetExtraVertColourPtr@d3d9_CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z
	dd ?GetFxEnvScaleX@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleX@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleX@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?RegisterPlugin@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dd ?d3d9_RenderHorizon@CClouds@@SAXXZ
	dd ?SetCustomEnvMapPipeAtomicDataDefaults@d3d9_CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z
	dd ?SetCustomEnvMapPipeMaterialDataDefaults@d3d9_CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z
	dd ?SetFxEnvScale@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvScale@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvScale@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTransScl@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvTransScl@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvTransScl@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?d3d9_UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z
	dd ?d3d9_UpdateDNWorkingIndex@@YAXI@Z
	dd ?UsesThisPipeline@d3d9_CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z
	dd ?d3d9_nvc@@YAXPAURpAtomic@@H@Z
	dd ?d3d9_nvcClump@@YAXPAURpClump@@H@Z
	dd ?pluginEnvAtmConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvAtmCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginEnvAtmDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginEnvMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPBXHH@Z
	dd ?pluginEnvMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginEnvMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd ?pluginExtraVertColourConstructorCB@d3d9_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
	dd ?pluginExtraVertColourDestructorCB@d3d9_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
	dd ?pluginExtraVertColourStreamGetSizeCB@d3d9_CCustomBuildingDNPipeline@@CAHPBXHH@Z
	dd ?pluginExtraVertColourStreamReadCB@d3d9_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginExtraVertColourStreamWriteCB@d3d9_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd ?pluginSpecMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginSpecMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginSpecMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginSpecMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPBXHH@Z
	dd ?pluginSpecMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginSpecMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd _d3d9_RpAnisotGetMaxSupportedMaxAnisotropy
	dd _d3d9_RpAnisotPluginAttach
	dd _d3d9_RpAnisotTextureGetMaxAnisotropy
	dd _d3d9_RpAnisotTextureSetMaxAnisotropy
	dd _d3d9_RwD3D9ChangeMultiSamplingLevels
	dd _d3d9_RwD3D9ChangeVideoMode
	dd _d3d9_RwD3D9DeviceSupportsDXTTexture
	dd _d3d9_RwD3D9EngineGetMaxMultiSamplingLevels
	dd _d3d9_RwD3D9EngineSetMultiSamplingLevels
	dd _d3d9_RwD3D9EngineSetRefreshRate
	dd _d3d9_RwD3D9GetCurrentD3DDevice
	dd _d3d9_RwD3D9SetRenderState
	dd _d3d9_RwD3D9SetStencilClear
	dd _d3d9_RxNodeDefinitionGetD3D9AtomicAllInOne
	dd _d3d9_RxNodeDefinitionGetD3D9ImmInstance
	dd _d3d9_RxNodeDefinitionGetD3D9SubmitNoLight
	dd _d3d9_RxNodeDefinitionGetD3D9WorldSectorAllInOne
	dd _d3d9__rpD3D9LightPluginAttach
	dd _d3d9__rpD3D9VertexShaderCacheOpen
	dd _d3d9__rpD3D9VertexShaderCachePurge
	dd _d3d9__rpGeometryNativeRead
	dd _d3d9__rpGeometryNativeSize
	dd _d3d9__rpGeometryNativeWrite
	dd _d3d9__rpMatFXPipelineAtomicSetup
	dd _d3d9__rpMatFXPipelineWorldSectorSetup
	dd _d3d9__rpMatFXPipelinesCreate
	dd _d3d9__rpMatFXPipelinesDestroy
	dd _d3d9__rpMatFXSetupBumpMapTexture
	dd _d3d9__rpMatFXSetupDualRenderState
	dd _d3d9__rpSkinD3D9CreatePlainPipe
	dd _d3d9__rpSkinDeinitialize
	dd _d3d9__rpSkinGeometryNativeRead
	dd _d3d9__rpSkinGeometryNativeSize
	dd _d3d9__rpSkinGeometryNativeWrite
	dd _d3d9__rpSkinInitialize
	dd _d3d9__rpSkinPipelinesDestroy
	dd _d3d9__rpWorldSectorNativeRead
	dd _d3d9__rpWorldSectorNativeSize
	dd _d3d9__rpWorldSectorNativeWrite
	dd _d3d9__rwD3D9DeviceGetRestoreCallback
	dd _d3d9__rwD3D9DeviceSetRestoreCallback
	dd _d3d9__rwD3D9Im3DRenderClose
	dd _d3d9__rwD3D9Im3DRenderOpen
	dd _d3d9__rwD3D9LightsClose
	dd _d3d9__rwD3D9LightsOpen
	dd _d3d9__rwDeviceGetHandle
	dd _d3d9__rwDeviceRegisterPlugin

.const
ALIGN 16
_PortRenderSet_d3d9 LABEL dword
	dd ??0d3d9_CCustomBuildingDNPipeline@@QAE@XZ
	dd ??0d3d9_CCustomBuildingPipeline@@QAE@XZ
	dd ??0d3d9_CCustomCarEnvMapPipeline@@QAE@XZ
	dd ??1d3d9_CCustomBuildingDNPipeline@@QAE@XZ
	dd ??1d3d9_CCustomBuildingPipeline@@QAE@XZ
	dd ??1d3d9_CCustomCarEnvMapPipeline@@QAE@XZ
	dd ?AllocEnvMapPipeAtomicData@d3d9_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z
	dd ?d3d9_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z
	dd ?d3d9_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z
	dd ?CreateCustomD3D9ObjPipe@d3d9_CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ
	dd ?CreateCustomObjPipe@d3d9_CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ
	dd ?CreateCustomObjPipe@d3d9_CCustomBuildingPipeline@@CAPAURxPipeline@@XZ
	dd ?CreatePipe@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dd ?CreatePipe@d3d9_CCustomBuildingPipeline@@SAHXZ
	dd ?CreatePipe@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dd ?CustomPipeAtomicSetup@d3d9_CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeAtomicSetup@d3d9_CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeAtomicSetup@d3d9_CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeMaterialSetup@d3d9_CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeMaterialSetup@d3d9_CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeMaterialSetup@d3d9_CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeRenderCB@d3d9_CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?CustomPipeRenderCB@d3d9_CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?CustomPipeRenderCB@d3d9_CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?d3d9_D3DPoolsClear@@YAXXZ
	dd ?d3d9_D3DPoolsInitialise@@YAXXZ
	dd ?d3d9_D3DPoolsReleaseIndexBuffers@@YAXH@Z
	dd ?d3d9_D3DPoolsReleaseTextures@@YAXH@Z
	dd ?d3d9_D3DPoolsSetEnabled@@YAXH@Z
	dd ?d3d9_D3DPoolsShutdown@@YAXXZ
	dd ?DestroyPipe@d3d9_CCustomBuildingDNPipeline@@SAXXZ
	dd ?DestroyPipe@d3d9_CCustomBuildingPipeline@@SAXXZ
	dd ?DestroyPipe@d3d9_CCustomCarEnvMapPipeline@@SAXXZ
	dd ?DuplicateCustomEnvMapPipeMaterialData@d3d9_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z
	dd ?ExtraVertColourPluginAttach@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dd ?d3d9_GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z
	dd ?GetExtraVertColourPtr@d3d9_CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z
	dd ?GetFxEnvScaleX@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleX@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleX@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@d3d9_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@d3d9_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?RegisterPlugin@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dd ?d3d9_RenderHorizon@CClouds@@SAXXZ
	dd ?SetCustomEnvMapPipeAtomicDataDefaults@d3d9_CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z
	dd ?SetCustomEnvMapPipeMaterialDataDefaults@d3d9_CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z
	dd ?SetFxEnvScale@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvScale@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvScale@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTransScl@d3d9_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvTransScl@d3d9_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvTransScl@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?d3d9_UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z
	dd ?d3d9_UpdateDNWorkingIndex@@YAXI@Z
	dd ?UsesThisPipeline@d3d9_CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z
	dd ?d3d9_nvc@@YAXPAURpAtomic@@H@Z
	dd ?d3d9_nvcClump@@YAXPAURpClump@@H@Z
	dd ?pluginEnvAtmConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvAtmCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginEnvAtmDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginEnvMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPBXHH@Z
	dd ?pluginEnvMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginEnvMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd ?pluginExtraVertColourConstructorCB@d3d9_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
	dd ?pluginExtraVertColourDestructorCB@d3d9_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
	dd ?pluginExtraVertColourStreamGetSizeCB@d3d9_CCustomBuildingDNPipeline@@CAHPBXHH@Z
	dd ?pluginExtraVertColourStreamReadCB@d3d9_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginExtraVertColourStreamWriteCB@d3d9_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd ?pluginSpecMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginSpecMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginSpecMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginSpecMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPBXHH@Z
	dd ?pluginSpecMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginSpecMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd _d3d9_RpAnisotGetMaxSupportedMaxAnisotropy
	dd _d3d9_RpAnisotPluginAttach
	dd _d3d9_RpAnisotTextureGetMaxAnisotropy
	dd _d3d9_RpAnisotTextureSetMaxAnisotropy
	dd _d3d9_RwD3D9ChangeMultiSamplingLevels
	dd _d3d9_RwD3D9ChangeVideoMode
	dd _d3d9_RwD3D9DeviceSupportsDXTTexture
	dd _d3d9_RwD3D9EngineGetMaxMultiSamplingLevels
	dd _d3d9_RwD3D9EngineSetMultiSamplingLevels
	dd _d3d9_RwD3D9EngineSetRefreshRate
	dd _d3d9_RwD3D9GetCurrentD3DDevice
	dd _d3d9_RwD3D9SetRenderState
	dd _d3d9_RwD3D9SetStencilClear
	dd _d3d9_RxNodeDefinitionGetD3D9AtomicAllInOne
	dd _d3d9_RxNodeDefinitionGetD3D9ImmInstance
	dd _d3d9_RxNodeDefinitionGetD3D9SubmitNoLight
	dd _d3d9_RxNodeDefinitionGetD3D9WorldSectorAllInOne
	dd _d3d9__rpD3D9LightPluginAttach
	dd _d3d9__rpD3D9VertexShaderCacheOpen
	dd _d3d9__rpD3D9VertexShaderCachePurge
	dd _d3d9__rpGeometryNativeRead
	dd _d3d9__rpGeometryNativeSize
	dd _d3d9__rpGeometryNativeWrite
	dd _d3d9__rpMatFXPipelineAtomicSetup
	dd _d3d9__rpMatFXPipelineWorldSectorSetup
	dd _d3d9__rpMatFXPipelinesCreate
	dd _d3d9__rpMatFXPipelinesDestroy
	dd _d3d9__rpMatFXSetupBumpMapTexture
	dd _d3d9__rpMatFXSetupDualRenderState
	dd _d3d9__rpSkinD3D9CreatePlainPipe
	dd _d3d9__rpSkinDeinitialize
	dd _d3d9__rpSkinGeometryNativeRead
	dd _d3d9__rpSkinGeometryNativeSize
	dd _d3d9__rpSkinGeometryNativeWrite
	dd _d3d9__rpSkinInitialize
	dd _d3d9__rpSkinPipelinesDestroy
	dd _d3d9__rpWorldSectorNativeRead
	dd _d3d9__rpWorldSectorNativeSize
	dd _d3d9__rpWorldSectorNativeWrite
	dd _d3d9__rwD3D9DeviceGetRestoreCallback
	dd _d3d9__rwD3D9DeviceSetRestoreCallback
	dd _d3d9__rwD3D9Im3DRenderClose
	dd _d3d9__rwD3D9Im3DRenderOpen
	dd _d3d9__rwD3D9LightsClose
	dd _d3d9__rwD3D9LightsOpen
	dd _d3d9__rwDeviceGetHandle
	dd _d3d9__rwDeviceRegisterPlugin
ALIGN 16
_PortRenderSet_mbr LABEL dword
	dd ??0mbr_CCustomBuildingDNPipeline@@QAE@XZ
	dd ??0mbr_CCustomBuildingPipeline@@QAE@XZ
	dd ??0mbr_CCustomCarEnvMapPipeline@@QAE@XZ
	dd ??1mbr_CCustomBuildingDNPipeline@@QAE@XZ
	dd ??1mbr_CCustomBuildingPipeline@@QAE@XZ
	dd ??1mbr_CCustomCarEnvMapPipeline@@QAE@XZ
	dd ?AllocEnvMapPipeAtomicData@mbr_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z
	dd ?mbr_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z
	dd ?mbr_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z
	dd ?CreateCustomD3D9ObjPipe@mbr_CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ
	dd ?CreateCustomObjPipe@mbr_CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ
	dd ?CreateCustomObjPipe@mbr_CCustomBuildingPipeline@@CAPAURxPipeline@@XZ
	dd ?CreatePipe@mbr_CCustomBuildingDNPipeline@@SAHXZ
	dd ?CreatePipe@mbr_CCustomBuildingPipeline@@SAHXZ
	dd ?CreatePipe@mbr_CCustomCarEnvMapPipeline@@SAHXZ
	dd ?CustomPipeAtomicSetup@mbr_CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeAtomicSetup@mbr_CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeAtomicSetup@mbr_CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z
	dd ?CustomPipeMaterialSetup@mbr_CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeMaterialSetup@mbr_CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeMaterialSetup@mbr_CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z
	dd ?CustomPipeRenderCB@mbr_CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?CustomPipeRenderCB@mbr_CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?CustomPipeRenderCB@mbr_CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z
	dd ?mbr_D3DPoolsClear@@YAXXZ
	dd ?mbr_D3DPoolsInitialise@@YAXXZ
	dd ?mbr_D3DPoolsReleaseIndexBuffers@@YAXH@Z
	dd ?mbr_D3DPoolsReleaseTextures@@YAXH@Z
	dd ?mbr_D3DPoolsSetEnabled@@YAXH@Z
	dd ?mbr_D3DPoolsShutdown@@YAXXZ
	dd ?DestroyPipe@mbr_CCustomBuildingDNPipeline@@SAXXZ
	dd ?DestroyPipe@mbr_CCustomBuildingPipeline@@SAXXZ
	dd ?DestroyPipe@mbr_CCustomCarEnvMapPipeline@@SAXXZ
	dd ?DuplicateCustomEnvMapPipeMaterialData@mbr_CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z
	dd ?ExtraVertColourPluginAttach@mbr_CCustomBuildingDNPipeline@@SAHXZ
	dd ?mbr_GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z
	dd ?GetExtraVertColourPtr@mbr_CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z
	dd ?GetFxEnvScaleX@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleX@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleX@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvScaleY@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclX@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@mbr_CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@mbr_CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxEnvTransSclY@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z
	dd ?GetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z
	dd ?RegisterPlugin@mbr_CCustomCarEnvMapPipeline@@SAHXZ
	dd ?mbr_RenderHorizon@CClouds@@SAXXZ
	dd ?SetCustomEnvMapPipeAtomicDataDefaults@mbr_CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z
	dd ?SetCustomEnvMapPipeMaterialDataDefaults@mbr_CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z
	dd ?SetFxEnvScale@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvScale@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvScale@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?SetFxEnvTransScl@mbr_CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvTransScl@mbr_CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxEnvTransScl@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z
	dd ?SetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z
	dd ?SetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z
	dd ?mbr_UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z
	dd ?mbr_UpdateDNWorkingIndex@@YAXI@Z
	dd ?UsesThisPipeline@mbr_CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z
	dd ?mbr_nvc@@YAXPAURpAtomic@@H@Z
	dd ?mbr_nvcClump@@YAXPAURpClump@@H@Z
	dd ?pluginEnvAtmConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvAtmCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginEnvAtmDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginEnvMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginEnvMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPBXHH@Z
	dd ?pluginEnvMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginEnvMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd ?pluginExtraVertColourConstructorCB@mbr_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
	dd ?pluginExtraVertColourDestructorCB@mbr_CCustomBuildingDNPipeline@@CAPAXPAXHH@Z
	dd ?pluginExtraVertColourStreamGetSizeCB@mbr_CCustomBuildingDNPipeline@@CAHPBXHH@Z
	dd ?pluginExtraVertColourStreamReadCB@mbr_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginExtraVertColourStreamWriteCB@mbr_CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd ?pluginSpecMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginSpecMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z
	dd ?pluginSpecMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z
	dd ?pluginSpecMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPBXHH@Z
	dd ?pluginSpecMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z
	dd ?pluginSpecMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z
	dd _mbr_RpAnisotGetMaxSupportedMaxAnisotropy
	dd _mbr_RpAnisotPluginAttach
	dd _mbr_RpAnisotTextureGetMaxAnisotropy
	dd _mbr_RpAnisotTextureSetMaxAnisotropy
	dd _mbr_RwD3D9ChangeMultiSamplingLevels
	dd _mbr_RwD3D9ChangeVideoMode
	dd _mbr_RwD3D9DeviceSupportsDXTTexture
	dd _mbr_RwD3D9EngineGetMaxMultiSamplingLevels
	dd _mbr_RwD3D9EngineSetMultiSamplingLevels
	dd _mbr_RwD3D9EngineSetRefreshRate
	dd _mbr_RwD3D9GetCurrentD3DDevice
	dd _mbr_RwD3D9SetRenderState
	dd _mbr_RwD3D9SetStencilClear
	dd _mbr_RxNodeDefinitionGetD3D9AtomicAllInOne
	dd _mbr_RxNodeDefinitionGetD3D9ImmInstance
	dd _mbr_RxNodeDefinitionGetD3D9SubmitNoLight
	dd _mbr_RxNodeDefinitionGetD3D9WorldSectorAllInOne
	dd _mbr__rpD3D9LightPluginAttach
	dd _mbr__rpD3D9VertexShaderCacheOpen
	dd _mbr__rpD3D9VertexShaderCachePurge
	dd _mbr__rpGeometryNativeRead
	dd _mbr__rpGeometryNativeSize
	dd _mbr__rpGeometryNativeWrite
	dd _mbr__rpMatFXPipelineAtomicSetup
	dd _mbr__rpMatFXPipelineWorldSectorSetup
	dd _mbr__rpMatFXPipelinesCreate
	dd _mbr__rpMatFXPipelinesDestroy
	dd _mbr__rpMatFXSetupBumpMapTexture
	dd _mbr__rpMatFXSetupDualRenderState
	dd _mbr__rpSkinD3D9CreatePlainPipe
	dd _mbr__rpSkinDeinitialize
	dd _mbr__rpSkinGeometryNativeRead
	dd _mbr__rpSkinGeometryNativeSize
	dd _mbr__rpSkinGeometryNativeWrite
	dd _mbr__rpSkinInitialize
	dd _mbr__rpSkinPipelinesDestroy
	dd _mbr__rpWorldSectorNativeRead
	dd _mbr__rpWorldSectorNativeSize
	dd _mbr__rpWorldSectorNativeWrite
	dd _mbr__rwD3D9DeviceGetRestoreCallback
	dd _mbr__rwD3D9DeviceSetRestoreCallback
	dd _mbr__rwD3D9Im3DRenderClose
	dd _mbr__rwD3D9Im3DRenderOpen
	dd _mbr__rwD3D9LightsClose
	dd _mbr__rwD3D9LightsOpen
	dd _mbr__rwDeviceGetHandle
	dd _mbr__rwDeviceRegisterPlugin

.code
ALIGN 16
??0CCustomBuildingDNPipeline@@QAE@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 0]
??0CCustomBuildingDNPipeline@@QAE@XZ ENDP
ALIGN 16
??0CCustomBuildingPipeline@@QAE@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 4]
??0CCustomBuildingPipeline@@QAE@XZ ENDP
ALIGN 16
??0CCustomCarEnvMapPipeline@@QAE@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 8]
??0CCustomCarEnvMapPipeline@@QAE@XZ ENDP
ALIGN 16
??1CCustomBuildingDNPipeline@@QAE@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 12]
??1CCustomBuildingDNPipeline@@QAE@XZ ENDP
ALIGN 16
??1CCustomBuildingPipeline@@QAE@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 16]
??1CCustomBuildingPipeline@@QAE@XZ ENDP
ALIGN 16
??1CCustomCarEnvMapPipeline@@QAE@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 20]
??1CCustomCarEnvMapPipeline@@QAE@XZ ENDP
ALIGN 16
?AllocEnvMapPipeAtomicData@CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 24]
?AllocEnvMapPipeAtomicData@CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeAtomicData@@PAURpAtomic@@@Z ENDP
ALIGN 16
?CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 28]
?CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPAUCustomEnvMapPipeMaterialDiskData@@PAUCustomEnvMapPipeMaterialData@@@Z ENDP
ALIGN 16
?CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 32]
?CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPAUCustomEnvMapPipeMaterialData@@PAUCustomEnvMapPipeMaterialDiskData@@@Z ENDP
ALIGN 16
?CreateCustomD3D9ObjPipe@CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 36]
?CreateCustomD3D9ObjPipe@CCustomCarEnvMapPipeline@@CAPAURxPipeline@@XZ ENDP
ALIGN 16
?CreateCustomObjPipe@CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 40]
?CreateCustomObjPipe@CCustomBuildingDNPipeline@@CAPAURxPipeline@@XZ ENDP
ALIGN 16
?CreateCustomObjPipe@CCustomBuildingPipeline@@CAPAURxPipeline@@XZ PROC
	jmp dword ptr [_PortRenderSetSlots + 44]
?CreateCustomObjPipe@CCustomBuildingPipeline@@CAPAURxPipeline@@XZ ENDP
ALIGN 16
?CreatePipe@CCustomBuildingDNPipeline@@SAHXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 48]
?CreatePipe@CCustomBuildingDNPipeline@@SAHXZ ENDP
ALIGN 16
?CreatePipe@CCustomBuildingPipeline@@SAHXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 52]
?CreatePipe@CCustomBuildingPipeline@@SAHXZ ENDP
ALIGN 16
?CreatePipe@CCustomCarEnvMapPipeline@@SAHXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 56]
?CreatePipe@CCustomCarEnvMapPipeline@@SAHXZ ENDP
ALIGN 16
?CustomPipeAtomicSetup@CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 60]
?CustomPipeAtomicSetup@CCustomBuildingDNPipeline@@SAPAURpAtomic@@PAU2@@Z ENDP
ALIGN 16
?CustomPipeAtomicSetup@CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 64]
?CustomPipeAtomicSetup@CCustomBuildingPipeline@@SAPAURpAtomic@@PAU2@@Z ENDP
ALIGN 16
?CustomPipeAtomicSetup@CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 68]
?CustomPipeAtomicSetup@CCustomCarEnvMapPipeline@@SAPAURpAtomic@@PAU2@@Z ENDP
ALIGN 16
?CustomPipeMaterialSetup@CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 72]
?CustomPipeMaterialSetup@CCustomBuildingDNPipeline@@CAPAURpMaterial@@PAU2@PAX@Z ENDP
ALIGN 16
?CustomPipeMaterialSetup@CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 76]
?CustomPipeMaterialSetup@CCustomBuildingPipeline@@CAPAURpMaterial@@PAU2@PAX@Z ENDP
ALIGN 16
?CustomPipeMaterialSetup@CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 80]
?CustomPipeMaterialSetup@CCustomCarEnvMapPipeline@@CAPAURpMaterial@@PAU2@PAX@Z ENDP
ALIGN 16
?CustomPipeRenderCB@CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 84]
?CustomPipeRenderCB@CCustomBuildingDNPipeline@@CAXPAURwResEntry@@PAXEI@Z ENDP
ALIGN 16
?CustomPipeRenderCB@CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 88]
?CustomPipeRenderCB@CCustomBuildingPipeline@@CAXPAURwResEntry@@PAXEI@Z ENDP
ALIGN 16
?CustomPipeRenderCB@CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 92]
?CustomPipeRenderCB@CCustomCarEnvMapPipeline@@CAXPAURwResEntry@@PAXEI@Z ENDP
ALIGN 16
?D3DPoolsClear@@YAXXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 96]
?D3DPoolsClear@@YAXXZ ENDP
ALIGN 16
?D3DPoolsInitialise@@YAXXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 100]
?D3DPoolsInitialise@@YAXXZ ENDP
ALIGN 16
?D3DPoolsReleaseIndexBuffers@@YAXH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 104]
?D3DPoolsReleaseIndexBuffers@@YAXH@Z ENDP
ALIGN 16
?D3DPoolsReleaseTextures@@YAXH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 108]
?D3DPoolsReleaseTextures@@YAXH@Z ENDP
ALIGN 16
?D3DPoolsSetEnabled@@YAXH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 112]
?D3DPoolsSetEnabled@@YAXH@Z ENDP
ALIGN 16
?D3DPoolsShutdown@@YAXXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 116]
?D3DPoolsShutdown@@YAXXZ ENDP
ALIGN 16
?DestroyPipe@CCustomBuildingDNPipeline@@SAXXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 120]
?DestroyPipe@CCustomBuildingDNPipeline@@SAXXZ ENDP
ALIGN 16
?DestroyPipe@CCustomBuildingPipeline@@SAXXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 124]
?DestroyPipe@CCustomBuildingPipeline@@SAXXZ ENDP
ALIGN 16
?DestroyPipe@CCustomCarEnvMapPipeline@@SAXXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 128]
?DestroyPipe@CCustomCarEnvMapPipeline@@SAXXZ ENDP
ALIGN 16
?DuplicateCustomEnvMapPipeMaterialData@CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 132]
?DuplicateCustomEnvMapPipeMaterialData@CCustomCarEnvMapPipeline@@SAPAUCustomEnvMapPipeMaterialData@@PAPAU2@@Z ENDP
ALIGN 16
?ExtraVertColourPluginAttach@CCustomBuildingDNPipeline@@SAHXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 136]
?ExtraVertColourPluginAttach@CCustomBuildingDNPipeline@@SAHXZ ENDP
ALIGN 16
?GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 140]
?GetExtraColorPtr@@YAPAURwRGBA@@PAURpGeometry@@@Z ENDP
ALIGN 16
?GetExtraVertColourPtr@CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 144]
?GetExtraVertColourPtr@CCustomBuildingDNPipeline@@SAPAEPAURpGeometry@@@Z ENDP
ALIGN 16
?GetFxEnvScaleX@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 148]
?GetFxEnvScaleX@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleX@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 152]
?GetFxEnvScaleX@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleX@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 156]
?GetFxEnvScaleX@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleY@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 160]
?GetFxEnvScaleY@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleY@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 164]
?GetFxEnvScaleY@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleY@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 168]
?GetFxEnvScaleY@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvShininess@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 172]
?GetFxEnvShininess@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvShininess@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 176]
?GetFxEnvShininess@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvShininess@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 180]
?GetFxEnvShininess@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTexture@CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 184]
?GetFxEnvTexture@CCustomBuildingDNPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTexture@CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 188]
?GetFxEnvTexture@CCustomBuildingPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTexture@CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 192]
?GetFxEnvTexture@CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclX@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 196]
?GetFxEnvTransSclX@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclX@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 200]
?GetFxEnvTransSclX@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclX@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 204]
?GetFxEnvTransSclX@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclY@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 208]
?GetFxEnvTransSclY@CCustomBuildingDNPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclY@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 212]
?GetFxEnvTransSclY@CCustomBuildingPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclY@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 216]
?GetFxEnvTransSclY@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 220]
?GetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAMPAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxSpecTexture@CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 224]
?GetFxSpecTexture@CCustomCarEnvMapPipeline@@SAPAURwTexture@@PAURpMaterial@@@Z ENDP
ALIGN 16
?RegisterPlugin@CCustomCarEnvMapPipeline@@SAHXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 228]
?RegisterPlugin@CCustomCarEnvMapPipeline@@SAHXZ ENDP
ALIGN 16
?RenderHorizon@CClouds@@SAXXZ PROC
	jmp dword ptr [_PortRenderSetSlots + 232]
?RenderHorizon@CClouds@@SAXXZ ENDP
ALIGN 16
?SetCustomEnvMapPipeAtomicDataDefaults@CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 236]
?SetCustomEnvMapPipeAtomicDataDefaults@CCustomCarEnvMapPipeline@@SAXPAUCustomEnvMapPipeAtomicData@@@Z ENDP
ALIGN 16
?SetCustomEnvMapPipeMaterialDataDefaults@CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 240]
?SetCustomEnvMapPipeMaterialDataDefaults@CCustomCarEnvMapPipeline@@CAXPAUCustomEnvMapPipeMaterialData@@@Z ENDP
ALIGN 16
?SetFxEnvScale@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 244]
?SetFxEnvScale@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvScale@CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 248]
?SetFxEnvScale@CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvScale@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 252]
?SetFxEnvScale@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvShininess@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 256]
?SetFxEnvShininess@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxEnvShininess@CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 260]
?SetFxEnvShininess@CCustomBuildingPipeline@@SAXPAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxEnvShininess@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 264]
?SetFxEnvShininess@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxEnvTexture@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 268]
?SetFxEnvTexture@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z ENDP
ALIGN 16
?SetFxEnvTexture@CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 272]
?SetFxEnvTexture@CCustomBuildingPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z ENDP
ALIGN 16
?SetFxEnvTexture@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 276]
?SetFxEnvTexture@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z ENDP
ALIGN 16
?SetFxEnvTransScl@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 280]
?SetFxEnvTransScl@CCustomBuildingDNPipeline@@SAXPAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvTransScl@CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 284]
?SetFxEnvTransScl@CCustomBuildingPipeline@@SAXPAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvTransScl@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 288]
?SetFxEnvTransScl@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 292]
?SetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxSpecTexture@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 296]
?SetFxSpecTexture@CCustomCarEnvMapPipeline@@SAXPAURpMaterial@@PAURwTexture@@@Z ENDP
ALIGN 16
?UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 300]
?UpdateAtomicPrelitColours@@YAXPAURpAtomic@@M@Z ENDP
ALIGN 16
?UpdateDNWorkingIndex@@YAXI@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 304]
?UpdateDNWorkingIndex@@YAXI@Z ENDP
ALIGN 16
?UsesThisPipeline@CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 308]
?UsesThisPipeline@CCustomBuildingDNPipeline@@SAHPAURpAtomic@@@Z ENDP
ALIGN 16
?nvc@@YAXPAURpAtomic@@H@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 312]
?nvc@@YAXPAURpAtomic@@H@Z ENDP
ALIGN 16
?nvcClump@@YAXPAURpClump@@H@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 316]
?nvcClump@@YAXPAURpClump@@H@Z ENDP
ALIGN 16
?pluginEnvAtmConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 320]
?pluginEnvAtmConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginEnvAtmCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 324]
?pluginEnvAtmCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z ENDP
ALIGN 16
?pluginEnvAtmDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 328]
?pluginEnvAtmDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginEnvMatConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 332]
?pluginEnvMatConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginEnvMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 336]
?pluginEnvMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z ENDP
ALIGN 16
?pluginEnvMatDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 340]
?pluginEnvMatDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginEnvMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 344]
?pluginEnvMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPBXHH@Z ENDP
ALIGN 16
?pluginEnvMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 348]
?pluginEnvMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z ENDP
ALIGN 16
?pluginEnvMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 352]
?pluginEnvMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourConstructorCB@CCustomBuildingDNPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 356]
?pluginExtraVertColourConstructorCB@CCustomBuildingDNPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourDestructorCB@CCustomBuildingDNPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 360]
?pluginExtraVertColourDestructorCB@CCustomBuildingDNPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourStreamGetSizeCB@CCustomBuildingDNPipeline@@CAHPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 364]
?pluginExtraVertColourStreamGetSizeCB@CCustomBuildingDNPipeline@@CAHPBXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourStreamReadCB@CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 368]
?pluginExtraVertColourStreamReadCB@CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourStreamWriteCB@CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 372]
?pluginExtraVertColourStreamWriteCB@CCustomBuildingDNPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z ENDP
ALIGN 16
?pluginSpecMatConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 376]
?pluginSpecMatConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginSpecMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 380]
?pluginSpecMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXPBXHH@Z ENDP
ALIGN 16
?pluginSpecMatDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 384]
?pluginSpecMatDestructorCB@CCustomCarEnvMapPipeline@@CAPAXPAXHH@Z ENDP
ALIGN 16
?pluginSpecMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 388]
?pluginSpecMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPBXHH@Z ENDP
ALIGN 16
?pluginSpecMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 392]
?pluginSpecMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPAXHH@Z ENDP
ALIGN 16
?pluginSpecMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z PROC
	jmp dword ptr [_PortRenderSetSlots + 396]
?pluginSpecMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPAURwStream@@PAU2@HPBXHH@Z ENDP
ALIGN 16
_RpAnisotGetMaxSupportedMaxAnisotropy PROC
	jmp dword ptr [_PortRenderSetSlots + 400]
_RpAnisotGetMaxSupportedMaxAnisotropy ENDP
ALIGN 16
_RpAnisotPluginAttach PROC
	jmp dword ptr [_PortRenderSetSlots + 404]
_RpAnisotPluginAttach ENDP
ALIGN 16
_RpAnisotTextureGetMaxAnisotropy PROC
	jmp dword ptr [_PortRenderSetSlots + 408]
_RpAnisotTextureGetMaxAnisotropy ENDP
ALIGN 16
_RpAnisotTextureSetMaxAnisotropy PROC
	jmp dword ptr [_PortRenderSetSlots + 412]
_RpAnisotTextureSetMaxAnisotropy ENDP
ALIGN 16
_RwD3D9ChangeMultiSamplingLevels PROC
	jmp dword ptr [_PortRenderSetSlots + 416]
_RwD3D9ChangeMultiSamplingLevels ENDP
ALIGN 16
_RwD3D9ChangeVideoMode PROC
	jmp dword ptr [_PortRenderSetSlots + 420]
_RwD3D9ChangeVideoMode ENDP
ALIGN 16
_RwD3D9DeviceSupportsDXTTexture PROC
	jmp dword ptr [_PortRenderSetSlots + 424]
_RwD3D9DeviceSupportsDXTTexture ENDP
ALIGN 16
_RwD3D9EngineGetMaxMultiSamplingLevels PROC
	jmp dword ptr [_PortRenderSetSlots + 428]
_RwD3D9EngineGetMaxMultiSamplingLevels ENDP
ALIGN 16
_RwD3D9EngineSetMultiSamplingLevels PROC
	jmp dword ptr [_PortRenderSetSlots + 432]
_RwD3D9EngineSetMultiSamplingLevels ENDP
ALIGN 16
_RwD3D9EngineSetRefreshRate PROC
	jmp dword ptr [_PortRenderSetSlots + 436]
_RwD3D9EngineSetRefreshRate ENDP
ALIGN 16
_RwD3D9GetCurrentD3DDevice PROC
	jmp dword ptr [_PortRenderSetSlots + 440]
_RwD3D9GetCurrentD3DDevice ENDP
ALIGN 16
_RwD3D9SetRenderState PROC
	jmp dword ptr [_PortRenderSetSlots + 444]
_RwD3D9SetRenderState ENDP
ALIGN 16
_RwD3D9SetStencilClear PROC
	jmp dword ptr [_PortRenderSetSlots + 448]
_RwD3D9SetStencilClear ENDP
ALIGN 16
_RxNodeDefinitionGetD3D9AtomicAllInOne PROC
	jmp dword ptr [_PortRenderSetSlots + 452]
_RxNodeDefinitionGetD3D9AtomicAllInOne ENDP
ALIGN 16
_RxNodeDefinitionGetD3D9ImmInstance PROC
	jmp dword ptr [_PortRenderSetSlots + 456]
_RxNodeDefinitionGetD3D9ImmInstance ENDP
ALIGN 16
_RxNodeDefinitionGetD3D9SubmitNoLight PROC
	jmp dword ptr [_PortRenderSetSlots + 460]
_RxNodeDefinitionGetD3D9SubmitNoLight ENDP
ALIGN 16
_RxNodeDefinitionGetD3D9WorldSectorAllInOne PROC
	jmp dword ptr [_PortRenderSetSlots + 464]
_RxNodeDefinitionGetD3D9WorldSectorAllInOne ENDP
ALIGN 16
__rpD3D9LightPluginAttach PROC
	jmp dword ptr [_PortRenderSetSlots + 468]
__rpD3D9LightPluginAttach ENDP
ALIGN 16
__rpD3D9VertexShaderCacheOpen PROC
	jmp dword ptr [_PortRenderSetSlots + 472]
__rpD3D9VertexShaderCacheOpen ENDP
ALIGN 16
__rpD3D9VertexShaderCachePurge PROC
	jmp dword ptr [_PortRenderSetSlots + 476]
__rpD3D9VertexShaderCachePurge ENDP
ALIGN 16
__rpGeometryNativeRead PROC
	jmp dword ptr [_PortRenderSetSlots + 480]
__rpGeometryNativeRead ENDP
ALIGN 16
__rpGeometryNativeSize PROC
	jmp dword ptr [_PortRenderSetSlots + 484]
__rpGeometryNativeSize ENDP
ALIGN 16
__rpGeometryNativeWrite PROC
	jmp dword ptr [_PortRenderSetSlots + 488]
__rpGeometryNativeWrite ENDP
ALIGN 16
__rpMatFXPipelineAtomicSetup PROC
	jmp dword ptr [_PortRenderSetSlots + 492]
__rpMatFXPipelineAtomicSetup ENDP
ALIGN 16
__rpMatFXPipelineWorldSectorSetup PROC
	jmp dword ptr [_PortRenderSetSlots + 496]
__rpMatFXPipelineWorldSectorSetup ENDP
ALIGN 16
__rpMatFXPipelinesCreate PROC
	jmp dword ptr [_PortRenderSetSlots + 500]
__rpMatFXPipelinesCreate ENDP
ALIGN 16
__rpMatFXPipelinesDestroy PROC
	jmp dword ptr [_PortRenderSetSlots + 504]
__rpMatFXPipelinesDestroy ENDP
ALIGN 16
__rpMatFXSetupBumpMapTexture PROC
	jmp dword ptr [_PortRenderSetSlots + 508]
__rpMatFXSetupBumpMapTexture ENDP
ALIGN 16
__rpMatFXSetupDualRenderState PROC
	jmp dword ptr [_PortRenderSetSlots + 512]
__rpMatFXSetupDualRenderState ENDP
ALIGN 16
__rpSkinD3D9CreatePlainPipe PROC
	jmp dword ptr [_PortRenderSetSlots + 516]
__rpSkinD3D9CreatePlainPipe ENDP
ALIGN 16
__rpSkinDeinitialize PROC
	jmp dword ptr [_PortRenderSetSlots + 520]
__rpSkinDeinitialize ENDP
ALIGN 16
__rpSkinGeometryNativeRead PROC
	jmp dword ptr [_PortRenderSetSlots + 524]
__rpSkinGeometryNativeRead ENDP
ALIGN 16
__rpSkinGeometryNativeSize PROC
	jmp dword ptr [_PortRenderSetSlots + 528]
__rpSkinGeometryNativeSize ENDP
ALIGN 16
__rpSkinGeometryNativeWrite PROC
	jmp dword ptr [_PortRenderSetSlots + 532]
__rpSkinGeometryNativeWrite ENDP
ALIGN 16
__rpSkinInitialize PROC
	jmp dword ptr [_PortRenderSetSlots + 536]
__rpSkinInitialize ENDP
ALIGN 16
__rpSkinPipelinesDestroy PROC
	jmp dword ptr [_PortRenderSetSlots + 540]
__rpSkinPipelinesDestroy ENDP
ALIGN 16
__rpWorldSectorNativeRead PROC
	jmp dword ptr [_PortRenderSetSlots + 544]
__rpWorldSectorNativeRead ENDP
ALIGN 16
__rpWorldSectorNativeSize PROC
	jmp dword ptr [_PortRenderSetSlots + 548]
__rpWorldSectorNativeSize ENDP
ALIGN 16
__rpWorldSectorNativeWrite PROC
	jmp dword ptr [_PortRenderSetSlots + 552]
__rpWorldSectorNativeWrite ENDP
ALIGN 16
__rwD3D9DeviceGetRestoreCallback PROC
	jmp dword ptr [_PortRenderSetSlots + 556]
__rwD3D9DeviceGetRestoreCallback ENDP
ALIGN 16
__rwD3D9DeviceSetRestoreCallback PROC
	jmp dword ptr [_PortRenderSetSlots + 560]
__rwD3D9DeviceSetRestoreCallback ENDP
ALIGN 16
__rwD3D9Im3DRenderClose PROC
	jmp dword ptr [_PortRenderSetSlots + 564]
__rwD3D9Im3DRenderClose ENDP
ALIGN 16
__rwD3D9Im3DRenderOpen PROC
	jmp dword ptr [_PortRenderSetSlots + 568]
__rwD3D9Im3DRenderOpen ENDP
ALIGN 16
__rwD3D9LightsClose PROC
	jmp dword ptr [_PortRenderSetSlots + 572]
__rwD3D9LightsClose ENDP
ALIGN 16
__rwD3D9LightsOpen PROC
	jmp dword ptr [_PortRenderSetSlots + 576]
__rwD3D9LightsOpen ENDP
ALIGN 16
__rwDeviceGetHandle PROC
	jmp dword ptr [_PortRenderSetSlots + 580]
__rwDeviceGetHandle ENDP
ALIGN 16
__rwDeviceRegisterPlugin PROC
	jmp dword ptr [_PortRenderSetSlots + 584]
__rwDeviceRegisterPlugin ENDP

END

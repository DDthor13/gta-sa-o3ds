; written by tools/windowsrender.py from render-sets.txt (#4688): the functions both renderer sets of the
; Windows exes define, dispatched: each a jump through its slot of PortRenderSetSlots, which holds the D3D9
; set's until render_sets.cpp's PortRenderSetSelect copies another set's row in
option casemap:none

EXTERN ??0d3d9_CCustomBuildingDNPipeline@@QEAA@XZ:PROC
EXTERN ??0d3d9_CCustomBuildingPipeline@@QEAA@XZ:PROC
EXTERN ??0d3d9_CCustomCarEnvMapPipeline@@QEAA@XZ:PROC
EXTERN ??1d3d9_CCustomBuildingDNPipeline@@QEAA@XZ:PROC
EXTERN ??1d3d9_CCustomBuildingPipeline@@QEAA@XZ:PROC
EXTERN ??1d3d9_CCustomCarEnvMapPipeline@@QEAA@XZ:PROC
EXTERN ?AllocEnvMapPipeAtomicData@d3d9_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z:PROC
EXTERN ?d3d9_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?d3d9_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z:PROC
EXTERN ?CreateCustomD3D9ObjPipe@d3d9_CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@d3d9_CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@d3d9_CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ:PROC
EXTERN ?CreatePipe@d3d9_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@d3d9_CCustomBuildingPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@d3d9_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?CustomPipeAtomicSetup@d3d9_CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@d3d9_CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@d3d9_CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z:PROC
EXTERN ?CustomPipeMaterialSetup@d3d9_CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@d3d9_CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@d3d9_CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z:PROC
EXTERN ?CustomPipeRenderCB@d3d9_CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@d3d9_CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@d3d9_CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z:PROC
EXTERN ?d3d9_D3DPoolsClear@@YAXXZ:PROC
EXTERN ?d3d9_D3DPoolsInitialise@@YAXXZ:PROC
EXTERN ?d3d9_D3DPoolsReleaseIndexBuffers@@YAXH@Z:PROC
EXTERN ?d3d9_D3DPoolsReleaseTextures@@YAXH@Z:PROC
EXTERN ?d3d9_D3DPoolsSetEnabled@@YAXH@Z:PROC
EXTERN ?d3d9_D3DPoolsShutdown@@YAXXZ:PROC
EXTERN ?DestroyPipe@d3d9_CCustomBuildingDNPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@d3d9_CCustomBuildingPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@d3d9_CCustomCarEnvMapPipeline@@SAXXZ:PROC
EXTERN ?DuplicateCustomEnvMapPipeMaterialData@d3d9_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z:PROC
EXTERN ?ExtraVertColourPluginAttach@d3d9_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?d3d9_GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z:PROC
EXTERN ?GetExtraVertColourPtr@d3d9_CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z:PROC
EXTERN ?GetFxEnvScaleX@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?RegisterPlugin@d3d9_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?d3d9_RenderHorizon@CClouds@@SAXXZ:PROC
EXTERN ?SetCustomEnvMapPipeAtomicDataDefaults@d3d9_CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z:PROC
EXTERN ?SetCustomEnvMapPipeMaterialDataDefaults@d3d9_CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?SetFxEnvScale@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTransScl@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?d3d9_UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z:PROC
EXTERN ?d3d9_UpdateDNWorkingIndex@@YAXI@Z:PROC
EXTERN ?UsesThisPipeline@d3d9_CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z:PROC
EXTERN ?d3d9_nvc@@YAXPEAURpAtomic@@H@Z:PROC
EXTERN ?d3d9_nvcClump@@YAXPEAURpClump@@H@Z:PROC
EXTERN ?pluginEnvAtmConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvAtmCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z:PROC
EXTERN ?pluginEnvAtmDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z:PROC
EXTERN ?pluginEnvMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z:PROC
EXTERN ?pluginEnvMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z:PROC
EXTERN ?pluginExtraVertColourConstructorCB@d3d9_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginExtraVertColourDestructorCB@d3d9_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamGetSizeCB@d3d9_CCustomBuildingDNPipeline@@CAHPEBXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamReadCB@d3d9_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamWriteCB@d3d9_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z:PROC
EXTERN ?pluginSpecMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginSpecMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z:PROC
EXTERN ?pluginSpecMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z:PROC
EXTERN ?pluginSpecMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z:PROC
EXTERN d3d9_RpAnisotGetMaxSupportedMaxAnisotropy:PROC
EXTERN d3d9_RpAnisotPluginAttach:PROC
EXTERN d3d9_RpAnisotTextureGetMaxAnisotropy:PROC
EXTERN d3d9_RpAnisotTextureSetMaxAnisotropy:PROC
EXTERN d3d9_RwD3D9ChangeMultiSamplingLevels:PROC
EXTERN d3d9_RwD3D9ChangeVideoMode:PROC
EXTERN d3d9_RwD3D9DeviceSupportsDXTTexture:PROC
EXTERN d3d9_RwD3D9EngineGetMaxMultiSamplingLevels:PROC
EXTERN d3d9_RwD3D9EngineSetMultiSamplingLevels:PROC
EXTERN d3d9_RwD3D9EngineSetRefreshRate:PROC
EXTERN d3d9_RwD3D9GetCurrentD3DDevice:PROC
EXTERN d3d9_RwD3D9SetRenderState:PROC
EXTERN d3d9_RwD3D9SetStencilClear:PROC
EXTERN d3d9_RxNodeDefinitionGetD3D9AtomicAllInOne:PROC
EXTERN d3d9_RxNodeDefinitionGetD3D9ImmInstance:PROC
EXTERN d3d9_RxNodeDefinitionGetD3D9SubmitNoLight:PROC
EXTERN d3d9_RxNodeDefinitionGetD3D9WorldSectorAllInOne:PROC
EXTERN d3d9__rpD3D9LightPluginAttach:PROC
EXTERN d3d9__rpD3D9VertexShaderCacheOpen:PROC
EXTERN d3d9__rpD3D9VertexShaderCachePurge:PROC
EXTERN d3d9__rpGeometryNativeRead:PROC
EXTERN d3d9__rpGeometryNativeSize:PROC
EXTERN d3d9__rpGeometryNativeWrite:PROC
EXTERN d3d9__rpMatFXPipelineAtomicSetup:PROC
EXTERN d3d9__rpMatFXPipelineWorldSectorSetup:PROC
EXTERN d3d9__rpMatFXPipelinesCreate:PROC
EXTERN d3d9__rpMatFXPipelinesDestroy:PROC
EXTERN d3d9__rpMatFXSetupBumpMapTexture:PROC
EXTERN d3d9__rpMatFXSetupDualRenderState:PROC
EXTERN d3d9__rpSkinD3D9CreatePlainPipe:PROC
EXTERN d3d9__rpSkinDeinitialize:PROC
EXTERN d3d9__rpSkinGeometryNativeRead:PROC
EXTERN d3d9__rpSkinGeometryNativeSize:PROC
EXTERN d3d9__rpSkinGeometryNativeWrite:PROC
EXTERN d3d9__rpSkinInitialize:PROC
EXTERN d3d9__rpSkinPipelinesDestroy:PROC
EXTERN d3d9__rpWorldSectorNativeRead:PROC
EXTERN d3d9__rpWorldSectorNativeSize:PROC
EXTERN d3d9__rpWorldSectorNativeWrite:PROC
EXTERN d3d9__rwD3D9DeviceGetRestoreCallback:PROC
EXTERN d3d9__rwD3D9DeviceSetRestoreCallback:PROC
EXTERN d3d9__rwD3D9Im3DRenderClose:PROC
EXTERN d3d9__rwD3D9Im3DRenderOpen:PROC
EXTERN d3d9__rwD3D9LightsClose:PROC
EXTERN d3d9__rwD3D9LightsOpen:PROC
EXTERN d3d9__rwDeviceGetHandle:PROC
EXTERN d3d9__rwDeviceRegisterPlugin:PROC
EXTERN ??0mbr_CCustomBuildingDNPipeline@@QEAA@XZ:PROC
EXTERN ??0mbr_CCustomBuildingPipeline@@QEAA@XZ:PROC
EXTERN ??0mbr_CCustomCarEnvMapPipeline@@QEAA@XZ:PROC
EXTERN ??1mbr_CCustomBuildingDNPipeline@@QEAA@XZ:PROC
EXTERN ??1mbr_CCustomBuildingPipeline@@QEAA@XZ:PROC
EXTERN ??1mbr_CCustomCarEnvMapPipeline@@QEAA@XZ:PROC
EXTERN ?AllocEnvMapPipeAtomicData@mbr_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z:PROC
EXTERN ?mbr_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?mbr_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z:PROC
EXTERN ?CreateCustomD3D9ObjPipe@mbr_CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@mbr_CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ:PROC
EXTERN ?CreateCustomObjPipe@mbr_CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ:PROC
EXTERN ?CreatePipe@mbr_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@mbr_CCustomBuildingPipeline@@SAHXZ:PROC
EXTERN ?CreatePipe@mbr_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?CustomPipeAtomicSetup@mbr_CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@mbr_CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z:PROC
EXTERN ?CustomPipeAtomicSetup@mbr_CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z:PROC
EXTERN ?CustomPipeMaterialSetup@mbr_CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@mbr_CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z:PROC
EXTERN ?CustomPipeMaterialSetup@mbr_CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z:PROC
EXTERN ?CustomPipeRenderCB@mbr_CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@mbr_CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z:PROC
EXTERN ?CustomPipeRenderCB@mbr_CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z:PROC
EXTERN ?mbr_D3DPoolsClear@@YAXXZ:PROC
EXTERN ?mbr_D3DPoolsInitialise@@YAXXZ:PROC
EXTERN ?mbr_D3DPoolsReleaseIndexBuffers@@YAXH@Z:PROC
EXTERN ?mbr_D3DPoolsReleaseTextures@@YAXH@Z:PROC
EXTERN ?mbr_D3DPoolsSetEnabled@@YAXH@Z:PROC
EXTERN ?mbr_D3DPoolsShutdown@@YAXXZ:PROC
EXTERN ?DestroyPipe@mbr_CCustomBuildingDNPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@mbr_CCustomBuildingPipeline@@SAXXZ:PROC
EXTERN ?DestroyPipe@mbr_CCustomCarEnvMapPipeline@@SAXXZ:PROC
EXTERN ?DuplicateCustomEnvMapPipeMaterialData@mbr_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z:PROC
EXTERN ?ExtraVertColourPluginAttach@mbr_CCustomBuildingDNPipeline@@SAHXZ:PROC
EXTERN ?mbr_GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z:PROC
EXTERN ?GetExtraVertColourPtr@mbr_CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z:PROC
EXTERN ?GetFxEnvScaleX@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleX@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvScaleY@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclX@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxEnvTransSclY@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z:PROC
EXTERN ?GetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z:PROC
EXTERN ?RegisterPlugin@mbr_CCustomCarEnvMapPipeline@@SAHXZ:PROC
EXTERN ?mbr_RenderHorizon@CClouds@@SAXXZ:PROC
EXTERN ?SetCustomEnvMapPipeAtomicDataDefaults@mbr_CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z:PROC
EXTERN ?SetCustomEnvMapPipeMaterialDataDefaults@mbr_CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z:PROC
EXTERN ?SetFxEnvScale@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvScale@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?SetFxEnvTransScl@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxEnvTransScl@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z:PROC
EXTERN ?SetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z:PROC
EXTERN ?SetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z:PROC
EXTERN ?mbr_UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z:PROC
EXTERN ?mbr_UpdateDNWorkingIndex@@YAXI@Z:PROC
EXTERN ?UsesThisPipeline@mbr_CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z:PROC
EXTERN ?mbr_nvc@@YAXPEAURpAtomic@@H@Z:PROC
EXTERN ?mbr_nvcClump@@YAXPEAURpClump@@H@Z:PROC
EXTERN ?pluginEnvAtmConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvAtmCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z:PROC
EXTERN ?pluginEnvAtmDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z:PROC
EXTERN ?pluginEnvMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z:PROC
EXTERN ?pluginEnvMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z:PROC
EXTERN ?pluginEnvMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z:PROC
EXTERN ?pluginExtraVertColourConstructorCB@mbr_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginExtraVertColourDestructorCB@mbr_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamGetSizeCB@mbr_CCustomBuildingDNPipeline@@CAHPEBXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamReadCB@mbr_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z:PROC
EXTERN ?pluginExtraVertColourStreamWriteCB@mbr_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z:PROC
EXTERN ?pluginSpecMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginSpecMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z:PROC
EXTERN ?pluginSpecMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z:PROC
EXTERN ?pluginSpecMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z:PROC
EXTERN ?pluginSpecMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z:PROC
EXTERN mbr_RpAnisotGetMaxSupportedMaxAnisotropy:PROC
EXTERN mbr_RpAnisotPluginAttach:PROC
EXTERN mbr_RpAnisotTextureGetMaxAnisotropy:PROC
EXTERN mbr_RpAnisotTextureSetMaxAnisotropy:PROC
EXTERN mbr_RwD3D9ChangeMultiSamplingLevels:PROC
EXTERN mbr_RwD3D9ChangeVideoMode:PROC
EXTERN mbr_RwD3D9DeviceSupportsDXTTexture:PROC
EXTERN mbr_RwD3D9EngineGetMaxMultiSamplingLevels:PROC
EXTERN mbr_RwD3D9EngineSetMultiSamplingLevels:PROC
EXTERN mbr_RwD3D9EngineSetRefreshRate:PROC
EXTERN mbr_RwD3D9GetCurrentD3DDevice:PROC
EXTERN mbr_RwD3D9SetRenderState:PROC
EXTERN mbr_RwD3D9SetStencilClear:PROC
EXTERN mbr_RxNodeDefinitionGetD3D9AtomicAllInOne:PROC
EXTERN mbr_RxNodeDefinitionGetD3D9ImmInstance:PROC
EXTERN mbr_RxNodeDefinitionGetD3D9SubmitNoLight:PROC
EXTERN mbr_RxNodeDefinitionGetD3D9WorldSectorAllInOne:PROC
EXTERN mbr__rpD3D9LightPluginAttach:PROC
EXTERN mbr__rpD3D9VertexShaderCacheOpen:PROC
EXTERN mbr__rpD3D9VertexShaderCachePurge:PROC
EXTERN mbr__rpGeometryNativeRead:PROC
EXTERN mbr__rpGeometryNativeSize:PROC
EXTERN mbr__rpGeometryNativeWrite:PROC
EXTERN mbr__rpMatFXPipelineAtomicSetup:PROC
EXTERN mbr__rpMatFXPipelineWorldSectorSetup:PROC
EXTERN mbr__rpMatFXPipelinesCreate:PROC
EXTERN mbr__rpMatFXPipelinesDestroy:PROC
EXTERN mbr__rpMatFXSetupBumpMapTexture:PROC
EXTERN mbr__rpMatFXSetupDualRenderState:PROC
EXTERN mbr__rpSkinD3D9CreatePlainPipe:PROC
EXTERN mbr__rpSkinDeinitialize:PROC
EXTERN mbr__rpSkinGeometryNativeRead:PROC
EXTERN mbr__rpSkinGeometryNativeSize:PROC
EXTERN mbr__rpSkinGeometryNativeWrite:PROC
EXTERN mbr__rpSkinInitialize:PROC
EXTERN mbr__rpSkinPipelinesDestroy:PROC
EXTERN mbr__rpWorldSectorNativeRead:PROC
EXTERN mbr__rpWorldSectorNativeSize:PROC
EXTERN mbr__rpWorldSectorNativeWrite:PROC
EXTERN mbr__rwD3D9DeviceGetRestoreCallback:PROC
EXTERN mbr__rwD3D9DeviceSetRestoreCallback:PROC
EXTERN mbr__rwD3D9Im3DRenderClose:PROC
EXTERN mbr__rwD3D9Im3DRenderOpen:PROC
EXTERN mbr__rwD3D9LightsClose:PROC
EXTERN mbr__rwD3D9LightsOpen:PROC
EXTERN mbr__rwDeviceGetHandle:PROC
EXTERN mbr__rwDeviceRegisterPlugin:PROC
PUBLIC ??0CCustomBuildingDNPipeline@@QEAA@XZ
PUBLIC ??0CCustomBuildingPipeline@@QEAA@XZ
PUBLIC ??0CCustomCarEnvMapPipeline@@QEAA@XZ
PUBLIC ??1CCustomBuildingDNPipeline@@QEAA@XZ
PUBLIC ??1CCustomBuildingPipeline@@QEAA@XZ
PUBLIC ??1CCustomCarEnvMapPipeline@@QEAA@XZ
PUBLIC ?AllocEnvMapPipeAtomicData@CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z
PUBLIC ?CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z
PUBLIC ?CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z
PUBLIC ?CreateCustomD3D9ObjPipe@CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ
PUBLIC ?CreateCustomObjPipe@CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ
PUBLIC ?CreateCustomObjPipe@CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ
PUBLIC ?CreatePipe@CCustomBuildingDNPipeline@@SAHXZ
PUBLIC ?CreatePipe@CCustomBuildingPipeline@@SAHXZ
PUBLIC ?CreatePipe@CCustomCarEnvMapPipeline@@SAHXZ
PUBLIC ?CustomPipeAtomicSetup@CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z
PUBLIC ?CustomPipeAtomicSetup@CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z
PUBLIC ?CustomPipeAtomicSetup@CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z
PUBLIC ?CustomPipeMaterialSetup@CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
PUBLIC ?CustomPipeMaterialSetup@CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
PUBLIC ?CustomPipeMaterialSetup@CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
PUBLIC ?CustomPipeRenderCB@CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
PUBLIC ?CustomPipeRenderCB@CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
PUBLIC ?CustomPipeRenderCB@CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
PUBLIC ?D3DPoolsClear@@YAXXZ
PUBLIC ?D3DPoolsInitialise@@YAXXZ
PUBLIC ?D3DPoolsReleaseIndexBuffers@@YAXH@Z
PUBLIC ?D3DPoolsReleaseTextures@@YAXH@Z
PUBLIC ?D3DPoolsSetEnabled@@YAXH@Z
PUBLIC ?D3DPoolsShutdown@@YAXXZ
PUBLIC ?DestroyPipe@CCustomBuildingDNPipeline@@SAXXZ
PUBLIC ?DestroyPipe@CCustomBuildingPipeline@@SAXXZ
PUBLIC ?DestroyPipe@CCustomCarEnvMapPipeline@@SAXXZ
PUBLIC ?DuplicateCustomEnvMapPipeMaterialData@CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z
PUBLIC ?ExtraVertColourPluginAttach@CCustomBuildingDNPipeline@@SAHXZ
PUBLIC ?GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z
PUBLIC ?GetExtraVertColourPtr@CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z
PUBLIC ?GetFxEnvScaleX@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleX@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleX@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleY@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleY@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvScaleY@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvShininess@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvShininess@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvShininess@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTexture@CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTexture@CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTexture@CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclX@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclX@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclX@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclY@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclY@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxEnvTransSclY@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
PUBLIC ?GetFxSpecTexture@CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
PUBLIC ?RegisterPlugin@CCustomCarEnvMapPipeline@@SAHXZ
PUBLIC ?RenderHorizon@CClouds@@SAXXZ
PUBLIC ?SetCustomEnvMapPipeAtomicDataDefaults@CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z
PUBLIC ?SetCustomEnvMapPipeMaterialDataDefaults@CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z
PUBLIC ?SetFxEnvScale@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvScale@CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvScale@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvShininess@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z
PUBLIC ?SetFxEnvShininess@CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z
PUBLIC ?SetFxEnvShininess@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
PUBLIC ?SetFxEnvTexture@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
PUBLIC ?SetFxEnvTexture@CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
PUBLIC ?SetFxEnvTexture@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
PUBLIC ?SetFxEnvTransScl@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvTransScl@CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
PUBLIC ?SetFxEnvTransScl@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
PUBLIC ?SetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
PUBLIC ?SetFxSpecTexture@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
PUBLIC ?UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z
PUBLIC ?UpdateDNWorkingIndex@@YAXI@Z
PUBLIC ?UsesThisPipeline@CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z
PUBLIC ?nvc@@YAXPEAURpAtomic@@H@Z
PUBLIC ?nvcClump@@YAXPEAURpClump@@H@Z
PUBLIC ?pluginEnvAtmConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginEnvAtmCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
PUBLIC ?pluginEnvAtmDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginEnvMatConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginEnvMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
PUBLIC ?pluginEnvMatDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginEnvMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
PUBLIC ?pluginEnvMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
PUBLIC ?pluginEnvMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
PUBLIC ?pluginExtraVertColourConstructorCB@CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginExtraVertColourDestructorCB@CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginExtraVertColourStreamGetSizeCB@CCustomBuildingDNPipeline@@CAHPEBXHH@Z
PUBLIC ?pluginExtraVertColourStreamReadCB@CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
PUBLIC ?pluginExtraVertColourStreamWriteCB@CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
PUBLIC ?pluginSpecMatConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginSpecMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
PUBLIC ?pluginSpecMatDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
PUBLIC ?pluginSpecMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
PUBLIC ?pluginSpecMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
PUBLIC ?pluginSpecMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
PUBLIC RpAnisotGetMaxSupportedMaxAnisotropy
PUBLIC RpAnisotPluginAttach
PUBLIC RpAnisotTextureGetMaxAnisotropy
PUBLIC RpAnisotTextureSetMaxAnisotropy
PUBLIC RwD3D9ChangeMultiSamplingLevels
PUBLIC RwD3D9ChangeVideoMode
PUBLIC RwD3D9DeviceSupportsDXTTexture
PUBLIC RwD3D9EngineGetMaxMultiSamplingLevels
PUBLIC RwD3D9EngineSetMultiSamplingLevels
PUBLIC RwD3D9EngineSetRefreshRate
PUBLIC RwD3D9GetCurrentD3DDevice
PUBLIC RwD3D9SetRenderState
PUBLIC RwD3D9SetStencilClear
PUBLIC RxNodeDefinitionGetD3D9AtomicAllInOne
PUBLIC RxNodeDefinitionGetD3D9ImmInstance
PUBLIC RxNodeDefinitionGetD3D9SubmitNoLight
PUBLIC RxNodeDefinitionGetD3D9WorldSectorAllInOne
PUBLIC _rpD3D9LightPluginAttach
PUBLIC _rpD3D9VertexShaderCacheOpen
PUBLIC _rpD3D9VertexShaderCachePurge
PUBLIC _rpGeometryNativeRead
PUBLIC _rpGeometryNativeSize
PUBLIC _rpGeometryNativeWrite
PUBLIC _rpMatFXPipelineAtomicSetup
PUBLIC _rpMatFXPipelineWorldSectorSetup
PUBLIC _rpMatFXPipelinesCreate
PUBLIC _rpMatFXPipelinesDestroy
PUBLIC _rpMatFXSetupBumpMapTexture
PUBLIC _rpMatFXSetupDualRenderState
PUBLIC _rpSkinD3D9CreatePlainPipe
PUBLIC _rpSkinDeinitialize
PUBLIC _rpSkinGeometryNativeRead
PUBLIC _rpSkinGeometryNativeSize
PUBLIC _rpSkinGeometryNativeWrite
PUBLIC _rpSkinInitialize
PUBLIC _rpSkinPipelinesDestroy
PUBLIC _rpWorldSectorNativeRead
PUBLIC _rpWorldSectorNativeSize
PUBLIC _rpWorldSectorNativeWrite
PUBLIC _rwD3D9DeviceGetRestoreCallback
PUBLIC _rwD3D9DeviceSetRestoreCallback
PUBLIC _rwD3D9Im3DRenderClose
PUBLIC _rwD3D9Im3DRenderOpen
PUBLIC _rwD3D9LightsClose
PUBLIC _rwD3D9LightsOpen
PUBLIC _rwDeviceGetHandle
PUBLIC _rwDeviceRegisterPlugin
PUBLIC PortRenderSetSlots
PUBLIC PortRenderSet_d3d9
PUBLIC PortRenderSet_mbr

.data
ALIGN 16
PortRenderSetSlots LABEL qword
	dq ??0d3d9_CCustomBuildingDNPipeline@@QEAA@XZ
	dq ??0d3d9_CCustomBuildingPipeline@@QEAA@XZ
	dq ??0d3d9_CCustomCarEnvMapPipeline@@QEAA@XZ
	dq ??1d3d9_CCustomBuildingDNPipeline@@QEAA@XZ
	dq ??1d3d9_CCustomBuildingPipeline@@QEAA@XZ
	dq ??1d3d9_CCustomCarEnvMapPipeline@@QEAA@XZ
	dq ?AllocEnvMapPipeAtomicData@d3d9_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z
	dq ?d3d9_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z
	dq ?d3d9_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z
	dq ?CreateCustomD3D9ObjPipe@d3d9_CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreateCustomObjPipe@d3d9_CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreateCustomObjPipe@d3d9_CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreatePipe@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dq ?CreatePipe@d3d9_CCustomBuildingPipeline@@SAHXZ
	dq ?CreatePipe@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dq ?CustomPipeAtomicSetup@d3d9_CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeAtomicSetup@d3d9_CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeAtomicSetup@d3d9_CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeMaterialSetup@d3d9_CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeMaterialSetup@d3d9_CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeMaterialSetup@d3d9_CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeRenderCB@d3d9_CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?CustomPipeRenderCB@d3d9_CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?CustomPipeRenderCB@d3d9_CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?d3d9_D3DPoolsClear@@YAXXZ
	dq ?d3d9_D3DPoolsInitialise@@YAXXZ
	dq ?d3d9_D3DPoolsReleaseIndexBuffers@@YAXH@Z
	dq ?d3d9_D3DPoolsReleaseTextures@@YAXH@Z
	dq ?d3d9_D3DPoolsSetEnabled@@YAXH@Z
	dq ?d3d9_D3DPoolsShutdown@@YAXXZ
	dq ?DestroyPipe@d3d9_CCustomBuildingDNPipeline@@SAXXZ
	dq ?DestroyPipe@d3d9_CCustomBuildingPipeline@@SAXXZ
	dq ?DestroyPipe@d3d9_CCustomCarEnvMapPipeline@@SAXXZ
	dq ?DuplicateCustomEnvMapPipeMaterialData@d3d9_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z
	dq ?ExtraVertColourPluginAttach@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dq ?d3d9_GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z
	dq ?GetExtraVertColourPtr@d3d9_CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z
	dq ?GetFxEnvScaleX@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleX@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleX@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?RegisterPlugin@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dq ?d3d9_RenderHorizon@CClouds@@SAXXZ
	dq ?SetCustomEnvMapPipeAtomicDataDefaults@d3d9_CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z
	dq ?SetCustomEnvMapPipeMaterialDataDefaults@d3d9_CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z
	dq ?SetFxEnvScale@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvScale@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvScale@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTransScl@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvTransScl@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvTransScl@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?d3d9_UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z
	dq ?d3d9_UpdateDNWorkingIndex@@YAXI@Z
	dq ?UsesThisPipeline@d3d9_CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z
	dq ?d3d9_nvc@@YAXPEAURpAtomic@@H@Z
	dq ?d3d9_nvcClump@@YAXPEAURpClump@@H@Z
	dq ?pluginEnvAtmConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvAtmCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginEnvAtmDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginEnvMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
	dq ?pluginEnvMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginEnvMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq ?pluginExtraVertColourConstructorCB@d3d9_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginExtraVertColourDestructorCB@d3d9_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginExtraVertColourStreamGetSizeCB@d3d9_CCustomBuildingDNPipeline@@CAHPEBXHH@Z
	dq ?pluginExtraVertColourStreamReadCB@d3d9_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginExtraVertColourStreamWriteCB@d3d9_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq ?pluginSpecMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginSpecMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginSpecMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginSpecMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
	dq ?pluginSpecMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginSpecMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq d3d9_RpAnisotGetMaxSupportedMaxAnisotropy
	dq d3d9_RpAnisotPluginAttach
	dq d3d9_RpAnisotTextureGetMaxAnisotropy
	dq d3d9_RpAnisotTextureSetMaxAnisotropy
	dq d3d9_RwD3D9ChangeMultiSamplingLevels
	dq d3d9_RwD3D9ChangeVideoMode
	dq d3d9_RwD3D9DeviceSupportsDXTTexture
	dq d3d9_RwD3D9EngineGetMaxMultiSamplingLevels
	dq d3d9_RwD3D9EngineSetMultiSamplingLevels
	dq d3d9_RwD3D9EngineSetRefreshRate
	dq d3d9_RwD3D9GetCurrentD3DDevice
	dq d3d9_RwD3D9SetRenderState
	dq d3d9_RwD3D9SetStencilClear
	dq d3d9_RxNodeDefinitionGetD3D9AtomicAllInOne
	dq d3d9_RxNodeDefinitionGetD3D9ImmInstance
	dq d3d9_RxNodeDefinitionGetD3D9SubmitNoLight
	dq d3d9_RxNodeDefinitionGetD3D9WorldSectorAllInOne
	dq d3d9__rpD3D9LightPluginAttach
	dq d3d9__rpD3D9VertexShaderCacheOpen
	dq d3d9__rpD3D9VertexShaderCachePurge
	dq d3d9__rpGeometryNativeRead
	dq d3d9__rpGeometryNativeSize
	dq d3d9__rpGeometryNativeWrite
	dq d3d9__rpMatFXPipelineAtomicSetup
	dq d3d9__rpMatFXPipelineWorldSectorSetup
	dq d3d9__rpMatFXPipelinesCreate
	dq d3d9__rpMatFXPipelinesDestroy
	dq d3d9__rpMatFXSetupBumpMapTexture
	dq d3d9__rpMatFXSetupDualRenderState
	dq d3d9__rpSkinD3D9CreatePlainPipe
	dq d3d9__rpSkinDeinitialize
	dq d3d9__rpSkinGeometryNativeRead
	dq d3d9__rpSkinGeometryNativeSize
	dq d3d9__rpSkinGeometryNativeWrite
	dq d3d9__rpSkinInitialize
	dq d3d9__rpSkinPipelinesDestroy
	dq d3d9__rpWorldSectorNativeRead
	dq d3d9__rpWorldSectorNativeSize
	dq d3d9__rpWorldSectorNativeWrite
	dq d3d9__rwD3D9DeviceGetRestoreCallback
	dq d3d9__rwD3D9DeviceSetRestoreCallback
	dq d3d9__rwD3D9Im3DRenderClose
	dq d3d9__rwD3D9Im3DRenderOpen
	dq d3d9__rwD3D9LightsClose
	dq d3d9__rwD3D9LightsOpen
	dq d3d9__rwDeviceGetHandle
	dq d3d9__rwDeviceRegisterPlugin

.const
ALIGN 16
PortRenderSet_d3d9 LABEL qword
	dq ??0d3d9_CCustomBuildingDNPipeline@@QEAA@XZ
	dq ??0d3d9_CCustomBuildingPipeline@@QEAA@XZ
	dq ??0d3d9_CCustomCarEnvMapPipeline@@QEAA@XZ
	dq ??1d3d9_CCustomBuildingDNPipeline@@QEAA@XZ
	dq ??1d3d9_CCustomBuildingPipeline@@QEAA@XZ
	dq ??1d3d9_CCustomCarEnvMapPipeline@@QEAA@XZ
	dq ?AllocEnvMapPipeAtomicData@d3d9_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z
	dq ?d3d9_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z
	dq ?d3d9_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z
	dq ?CreateCustomD3D9ObjPipe@d3d9_CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreateCustomObjPipe@d3d9_CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreateCustomObjPipe@d3d9_CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreatePipe@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dq ?CreatePipe@d3d9_CCustomBuildingPipeline@@SAHXZ
	dq ?CreatePipe@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dq ?CustomPipeAtomicSetup@d3d9_CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeAtomicSetup@d3d9_CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeAtomicSetup@d3d9_CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeMaterialSetup@d3d9_CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeMaterialSetup@d3d9_CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeMaterialSetup@d3d9_CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeRenderCB@d3d9_CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?CustomPipeRenderCB@d3d9_CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?CustomPipeRenderCB@d3d9_CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?d3d9_D3DPoolsClear@@YAXXZ
	dq ?d3d9_D3DPoolsInitialise@@YAXXZ
	dq ?d3d9_D3DPoolsReleaseIndexBuffers@@YAXH@Z
	dq ?d3d9_D3DPoolsReleaseTextures@@YAXH@Z
	dq ?d3d9_D3DPoolsSetEnabled@@YAXH@Z
	dq ?d3d9_D3DPoolsShutdown@@YAXXZ
	dq ?DestroyPipe@d3d9_CCustomBuildingDNPipeline@@SAXXZ
	dq ?DestroyPipe@d3d9_CCustomBuildingPipeline@@SAXXZ
	dq ?DestroyPipe@d3d9_CCustomCarEnvMapPipeline@@SAXXZ
	dq ?DuplicateCustomEnvMapPipeMaterialData@d3d9_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z
	dq ?ExtraVertColourPluginAttach@d3d9_CCustomBuildingDNPipeline@@SAHXZ
	dq ?d3d9_GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z
	dq ?GetExtraVertColourPtr@d3d9_CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z
	dq ?GetFxEnvScaleX@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleX@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleX@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@d3d9_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@d3d9_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?RegisterPlugin@d3d9_CCustomCarEnvMapPipeline@@SAHXZ
	dq ?d3d9_RenderHorizon@CClouds@@SAXXZ
	dq ?SetCustomEnvMapPipeAtomicDataDefaults@d3d9_CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z
	dq ?SetCustomEnvMapPipeMaterialDataDefaults@d3d9_CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z
	dq ?SetFxEnvScale@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvScale@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvScale@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvShininess@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvShininess@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvShininess@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvTexture@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTexture@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTransScl@d3d9_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvTransScl@d3d9_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvTransScl@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxSpecSpecularity@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxSpecTexture@d3d9_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?d3d9_UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z
	dq ?d3d9_UpdateDNWorkingIndex@@YAXI@Z
	dq ?UsesThisPipeline@d3d9_CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z
	dq ?d3d9_nvc@@YAXPEAURpAtomic@@H@Z
	dq ?d3d9_nvcClump@@YAXPEAURpClump@@H@Z
	dq ?pluginEnvAtmConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvAtmCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginEnvAtmDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginEnvMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
	dq ?pluginEnvMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginEnvMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq ?pluginExtraVertColourConstructorCB@d3d9_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginExtraVertColourDestructorCB@d3d9_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginExtraVertColourStreamGetSizeCB@d3d9_CCustomBuildingDNPipeline@@CAHPEBXHH@Z
	dq ?pluginExtraVertColourStreamReadCB@d3d9_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginExtraVertColourStreamWriteCB@d3d9_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq ?pluginSpecMatConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginSpecMatCopyConstructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginSpecMatDestructorCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginSpecMatStreamGetSizeCB@d3d9_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
	dq ?pluginSpecMatStreamReadCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginSpecMatStreamWriteCB@d3d9_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq d3d9_RpAnisotGetMaxSupportedMaxAnisotropy
	dq d3d9_RpAnisotPluginAttach
	dq d3d9_RpAnisotTextureGetMaxAnisotropy
	dq d3d9_RpAnisotTextureSetMaxAnisotropy
	dq d3d9_RwD3D9ChangeMultiSamplingLevels
	dq d3d9_RwD3D9ChangeVideoMode
	dq d3d9_RwD3D9DeviceSupportsDXTTexture
	dq d3d9_RwD3D9EngineGetMaxMultiSamplingLevels
	dq d3d9_RwD3D9EngineSetMultiSamplingLevels
	dq d3d9_RwD3D9EngineSetRefreshRate
	dq d3d9_RwD3D9GetCurrentD3DDevice
	dq d3d9_RwD3D9SetRenderState
	dq d3d9_RwD3D9SetStencilClear
	dq d3d9_RxNodeDefinitionGetD3D9AtomicAllInOne
	dq d3d9_RxNodeDefinitionGetD3D9ImmInstance
	dq d3d9_RxNodeDefinitionGetD3D9SubmitNoLight
	dq d3d9_RxNodeDefinitionGetD3D9WorldSectorAllInOne
	dq d3d9__rpD3D9LightPluginAttach
	dq d3d9__rpD3D9VertexShaderCacheOpen
	dq d3d9__rpD3D9VertexShaderCachePurge
	dq d3d9__rpGeometryNativeRead
	dq d3d9__rpGeometryNativeSize
	dq d3d9__rpGeometryNativeWrite
	dq d3d9__rpMatFXPipelineAtomicSetup
	dq d3d9__rpMatFXPipelineWorldSectorSetup
	dq d3d9__rpMatFXPipelinesCreate
	dq d3d9__rpMatFXPipelinesDestroy
	dq d3d9__rpMatFXSetupBumpMapTexture
	dq d3d9__rpMatFXSetupDualRenderState
	dq d3d9__rpSkinD3D9CreatePlainPipe
	dq d3d9__rpSkinDeinitialize
	dq d3d9__rpSkinGeometryNativeRead
	dq d3d9__rpSkinGeometryNativeSize
	dq d3d9__rpSkinGeometryNativeWrite
	dq d3d9__rpSkinInitialize
	dq d3d9__rpSkinPipelinesDestroy
	dq d3d9__rpWorldSectorNativeRead
	dq d3d9__rpWorldSectorNativeSize
	dq d3d9__rpWorldSectorNativeWrite
	dq d3d9__rwD3D9DeviceGetRestoreCallback
	dq d3d9__rwD3D9DeviceSetRestoreCallback
	dq d3d9__rwD3D9Im3DRenderClose
	dq d3d9__rwD3D9Im3DRenderOpen
	dq d3d9__rwD3D9LightsClose
	dq d3d9__rwD3D9LightsOpen
	dq d3d9__rwDeviceGetHandle
	dq d3d9__rwDeviceRegisterPlugin
ALIGN 16
PortRenderSet_mbr LABEL qword
	dq ??0mbr_CCustomBuildingDNPipeline@@QEAA@XZ
	dq ??0mbr_CCustomBuildingPipeline@@QEAA@XZ
	dq ??0mbr_CCustomCarEnvMapPipeline@@QEAA@XZ
	dq ??1mbr_CCustomBuildingDNPipeline@@QEAA@XZ
	dq ??1mbr_CCustomBuildingPipeline@@QEAA@XZ
	dq ??1mbr_CCustomCarEnvMapPipeline@@QEAA@XZ
	dq ?AllocEnvMapPipeAtomicData@mbr_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z
	dq ?mbr_CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z
	dq ?mbr_CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z
	dq ?CreateCustomD3D9ObjPipe@mbr_CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreateCustomObjPipe@mbr_CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreateCustomObjPipe@mbr_CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ
	dq ?CreatePipe@mbr_CCustomBuildingDNPipeline@@SAHXZ
	dq ?CreatePipe@mbr_CCustomBuildingPipeline@@SAHXZ
	dq ?CreatePipe@mbr_CCustomCarEnvMapPipeline@@SAHXZ
	dq ?CustomPipeAtomicSetup@mbr_CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeAtomicSetup@mbr_CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeAtomicSetup@mbr_CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z
	dq ?CustomPipeMaterialSetup@mbr_CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeMaterialSetup@mbr_CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeMaterialSetup@mbr_CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z
	dq ?CustomPipeRenderCB@mbr_CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?CustomPipeRenderCB@mbr_CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?CustomPipeRenderCB@mbr_CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z
	dq ?mbr_D3DPoolsClear@@YAXXZ
	dq ?mbr_D3DPoolsInitialise@@YAXXZ
	dq ?mbr_D3DPoolsReleaseIndexBuffers@@YAXH@Z
	dq ?mbr_D3DPoolsReleaseTextures@@YAXH@Z
	dq ?mbr_D3DPoolsSetEnabled@@YAXH@Z
	dq ?mbr_D3DPoolsShutdown@@YAXXZ
	dq ?DestroyPipe@mbr_CCustomBuildingDNPipeline@@SAXXZ
	dq ?DestroyPipe@mbr_CCustomBuildingPipeline@@SAXXZ
	dq ?DestroyPipe@mbr_CCustomCarEnvMapPipeline@@SAXXZ
	dq ?DuplicateCustomEnvMapPipeMaterialData@mbr_CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z
	dq ?ExtraVertColourPluginAttach@mbr_CCustomBuildingDNPipeline@@SAHXZ
	dq ?mbr_GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z
	dq ?GetExtraVertColourPtr@mbr_CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z
	dq ?GetFxEnvScaleX@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleX@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleX@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvScaleY@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclX@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@mbr_CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@mbr_CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxEnvTransSclY@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z
	dq ?GetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z
	dq ?RegisterPlugin@mbr_CCustomCarEnvMapPipeline@@SAHXZ
	dq ?mbr_RenderHorizon@CClouds@@SAXXZ
	dq ?SetCustomEnvMapPipeAtomicDataDefaults@mbr_CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z
	dq ?SetCustomEnvMapPipeMaterialDataDefaults@mbr_CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z
	dq ?SetFxEnvScale@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvScale@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvScale@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvShininess@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvShininess@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvShininess@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxEnvTexture@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTexture@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTexture@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?SetFxEnvTransScl@mbr_CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvTransScl@mbr_CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxEnvTransScl@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z
	dq ?SetFxSpecSpecularity@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z
	dq ?SetFxSpecTexture@mbr_CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z
	dq ?mbr_UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z
	dq ?mbr_UpdateDNWorkingIndex@@YAXI@Z
	dq ?UsesThisPipeline@mbr_CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z
	dq ?mbr_nvc@@YAXPEAURpAtomic@@H@Z
	dq ?mbr_nvcClump@@YAXPEAURpClump@@H@Z
	dq ?pluginEnvAtmConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvAtmCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginEnvAtmDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginEnvMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginEnvMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
	dq ?pluginEnvMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginEnvMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq ?pluginExtraVertColourConstructorCB@mbr_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginExtraVertColourDestructorCB@mbr_CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginExtraVertColourStreamGetSizeCB@mbr_CCustomBuildingDNPipeline@@CAHPEBXHH@Z
	dq ?pluginExtraVertColourStreamReadCB@mbr_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginExtraVertColourStreamWriteCB@mbr_CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq ?pluginSpecMatConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginSpecMatCopyConstructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z
	dq ?pluginSpecMatDestructorCB@mbr_CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z
	dq ?pluginSpecMatStreamGetSizeCB@mbr_CCustomCarEnvMapPipeline@@CAHPEBXHH@Z
	dq ?pluginSpecMatStreamReadCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z
	dq ?pluginSpecMatStreamWriteCB@mbr_CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z
	dq mbr_RpAnisotGetMaxSupportedMaxAnisotropy
	dq mbr_RpAnisotPluginAttach
	dq mbr_RpAnisotTextureGetMaxAnisotropy
	dq mbr_RpAnisotTextureSetMaxAnisotropy
	dq mbr_RwD3D9ChangeMultiSamplingLevels
	dq mbr_RwD3D9ChangeVideoMode
	dq mbr_RwD3D9DeviceSupportsDXTTexture
	dq mbr_RwD3D9EngineGetMaxMultiSamplingLevels
	dq mbr_RwD3D9EngineSetMultiSamplingLevels
	dq mbr_RwD3D9EngineSetRefreshRate
	dq mbr_RwD3D9GetCurrentD3DDevice
	dq mbr_RwD3D9SetRenderState
	dq mbr_RwD3D9SetStencilClear
	dq mbr_RxNodeDefinitionGetD3D9AtomicAllInOne
	dq mbr_RxNodeDefinitionGetD3D9ImmInstance
	dq mbr_RxNodeDefinitionGetD3D9SubmitNoLight
	dq mbr_RxNodeDefinitionGetD3D9WorldSectorAllInOne
	dq mbr__rpD3D9LightPluginAttach
	dq mbr__rpD3D9VertexShaderCacheOpen
	dq mbr__rpD3D9VertexShaderCachePurge
	dq mbr__rpGeometryNativeRead
	dq mbr__rpGeometryNativeSize
	dq mbr__rpGeometryNativeWrite
	dq mbr__rpMatFXPipelineAtomicSetup
	dq mbr__rpMatFXPipelineWorldSectorSetup
	dq mbr__rpMatFXPipelinesCreate
	dq mbr__rpMatFXPipelinesDestroy
	dq mbr__rpMatFXSetupBumpMapTexture
	dq mbr__rpMatFXSetupDualRenderState
	dq mbr__rpSkinD3D9CreatePlainPipe
	dq mbr__rpSkinDeinitialize
	dq mbr__rpSkinGeometryNativeRead
	dq mbr__rpSkinGeometryNativeSize
	dq mbr__rpSkinGeometryNativeWrite
	dq mbr__rpSkinInitialize
	dq mbr__rpSkinPipelinesDestroy
	dq mbr__rpWorldSectorNativeRead
	dq mbr__rpWorldSectorNativeSize
	dq mbr__rpWorldSectorNativeWrite
	dq mbr__rwD3D9DeviceGetRestoreCallback
	dq mbr__rwD3D9DeviceSetRestoreCallback
	dq mbr__rwD3D9Im3DRenderClose
	dq mbr__rwD3D9Im3DRenderOpen
	dq mbr__rwD3D9LightsClose
	dq mbr__rwD3D9LightsOpen
	dq mbr__rwDeviceGetHandle
	dq mbr__rwDeviceRegisterPlugin

.code
ALIGN 16
??0CCustomBuildingDNPipeline@@QEAA@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 0]
??0CCustomBuildingDNPipeline@@QEAA@XZ ENDP
ALIGN 16
??0CCustomBuildingPipeline@@QEAA@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 8]
??0CCustomBuildingPipeline@@QEAA@XZ ENDP
ALIGN 16
??0CCustomCarEnvMapPipeline@@QEAA@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 16]
??0CCustomCarEnvMapPipeline@@QEAA@XZ ENDP
ALIGN 16
??1CCustomBuildingDNPipeline@@QEAA@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 24]
??1CCustomBuildingDNPipeline@@QEAA@XZ ENDP
ALIGN 16
??1CCustomBuildingPipeline@@QEAA@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 32]
??1CCustomBuildingPipeline@@QEAA@XZ ENDP
ALIGN 16
??1CCustomCarEnvMapPipeline@@QEAA@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 40]
??1CCustomCarEnvMapPipeline@@QEAA@XZ ENDP
ALIGN 16
?AllocEnvMapPipeAtomicData@CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 48]
?AllocEnvMapPipeAtomicData@CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeAtomicData@@PEAURpAtomic@@@Z ENDP
ALIGN 16
?CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 56]
?CopyCustomEnvMapPipeMaterialDataDiskToMem@@YAXPEAUCustomEnvMapPipeMaterialDiskData@@PEAUCustomEnvMapPipeMaterialData@@@Z ENDP
ALIGN 16
?CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 64]
?CopyCustomEnvMapPipeMaterialDataMemToDisk@@YAXPEAUCustomEnvMapPipeMaterialData@@PEAUCustomEnvMapPipeMaterialDiskData@@@Z ENDP
ALIGN 16
?CreateCustomD3D9ObjPipe@CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 72]
?CreateCustomD3D9ObjPipe@CCustomCarEnvMapPipeline@@CAPEAURxPipeline@@XZ ENDP
ALIGN 16
?CreateCustomObjPipe@CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 80]
?CreateCustomObjPipe@CCustomBuildingDNPipeline@@CAPEAURxPipeline@@XZ ENDP
ALIGN 16
?CreateCustomObjPipe@CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ PROC
	jmp qword ptr [PortRenderSetSlots + 88]
?CreateCustomObjPipe@CCustomBuildingPipeline@@CAPEAURxPipeline@@XZ ENDP
ALIGN 16
?CreatePipe@CCustomBuildingDNPipeline@@SAHXZ PROC
	jmp qword ptr [PortRenderSetSlots + 96]
?CreatePipe@CCustomBuildingDNPipeline@@SAHXZ ENDP
ALIGN 16
?CreatePipe@CCustomBuildingPipeline@@SAHXZ PROC
	jmp qword ptr [PortRenderSetSlots + 104]
?CreatePipe@CCustomBuildingPipeline@@SAHXZ ENDP
ALIGN 16
?CreatePipe@CCustomCarEnvMapPipeline@@SAHXZ PROC
	jmp qword ptr [PortRenderSetSlots + 112]
?CreatePipe@CCustomCarEnvMapPipeline@@SAHXZ ENDP
ALIGN 16
?CustomPipeAtomicSetup@CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 120]
?CustomPipeAtomicSetup@CCustomBuildingDNPipeline@@SAPEAURpAtomic@@PEAU2@@Z ENDP
ALIGN 16
?CustomPipeAtomicSetup@CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 128]
?CustomPipeAtomicSetup@CCustomBuildingPipeline@@SAPEAURpAtomic@@PEAU2@@Z ENDP
ALIGN 16
?CustomPipeAtomicSetup@CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 136]
?CustomPipeAtomicSetup@CCustomCarEnvMapPipeline@@SAPEAURpAtomic@@PEAU2@@Z ENDP
ALIGN 16
?CustomPipeMaterialSetup@CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z PROC
	jmp qword ptr [PortRenderSetSlots + 144]
?CustomPipeMaterialSetup@CCustomBuildingDNPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z ENDP
ALIGN 16
?CustomPipeMaterialSetup@CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z PROC
	jmp qword ptr [PortRenderSetSlots + 152]
?CustomPipeMaterialSetup@CCustomBuildingPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z ENDP
ALIGN 16
?CustomPipeMaterialSetup@CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z PROC
	jmp qword ptr [PortRenderSetSlots + 160]
?CustomPipeMaterialSetup@CCustomCarEnvMapPipeline@@CAPEAURpMaterial@@PEAU2@PEAX@Z ENDP
ALIGN 16
?CustomPipeRenderCB@CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z PROC
	jmp qword ptr [PortRenderSetSlots + 168]
?CustomPipeRenderCB@CCustomBuildingDNPipeline@@CAXPEAURwResEntry@@PEAXEI@Z ENDP
ALIGN 16
?CustomPipeRenderCB@CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z PROC
	jmp qword ptr [PortRenderSetSlots + 176]
?CustomPipeRenderCB@CCustomBuildingPipeline@@CAXPEAURwResEntry@@PEAXEI@Z ENDP
ALIGN 16
?CustomPipeRenderCB@CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z PROC
	jmp qword ptr [PortRenderSetSlots + 184]
?CustomPipeRenderCB@CCustomCarEnvMapPipeline@@CAXPEAURwResEntry@@PEAXEI@Z ENDP
ALIGN 16
?D3DPoolsClear@@YAXXZ PROC
	jmp qword ptr [PortRenderSetSlots + 192]
?D3DPoolsClear@@YAXXZ ENDP
ALIGN 16
?D3DPoolsInitialise@@YAXXZ PROC
	jmp qword ptr [PortRenderSetSlots + 200]
?D3DPoolsInitialise@@YAXXZ ENDP
ALIGN 16
?D3DPoolsReleaseIndexBuffers@@YAXH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 208]
?D3DPoolsReleaseIndexBuffers@@YAXH@Z ENDP
ALIGN 16
?D3DPoolsReleaseTextures@@YAXH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 216]
?D3DPoolsReleaseTextures@@YAXH@Z ENDP
ALIGN 16
?D3DPoolsSetEnabled@@YAXH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 224]
?D3DPoolsSetEnabled@@YAXH@Z ENDP
ALIGN 16
?D3DPoolsShutdown@@YAXXZ PROC
	jmp qword ptr [PortRenderSetSlots + 232]
?D3DPoolsShutdown@@YAXXZ ENDP
ALIGN 16
?DestroyPipe@CCustomBuildingDNPipeline@@SAXXZ PROC
	jmp qword ptr [PortRenderSetSlots + 240]
?DestroyPipe@CCustomBuildingDNPipeline@@SAXXZ ENDP
ALIGN 16
?DestroyPipe@CCustomBuildingPipeline@@SAXXZ PROC
	jmp qword ptr [PortRenderSetSlots + 248]
?DestroyPipe@CCustomBuildingPipeline@@SAXXZ ENDP
ALIGN 16
?DestroyPipe@CCustomCarEnvMapPipeline@@SAXXZ PROC
	jmp qword ptr [PortRenderSetSlots + 256]
?DestroyPipe@CCustomCarEnvMapPipeline@@SAXXZ ENDP
ALIGN 16
?DuplicateCustomEnvMapPipeMaterialData@CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 264]
?DuplicateCustomEnvMapPipeMaterialData@CCustomCarEnvMapPipeline@@SAPEAUCustomEnvMapPipeMaterialData@@PEAPEAU2@@Z ENDP
ALIGN 16
?ExtraVertColourPluginAttach@CCustomBuildingDNPipeline@@SAHXZ PROC
	jmp qword ptr [PortRenderSetSlots + 272]
?ExtraVertColourPluginAttach@CCustomBuildingDNPipeline@@SAHXZ ENDP
ALIGN 16
?GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 280]
?GetExtraColorPtr@@YAPEAURwRGBA@@PEAURpGeometry@@@Z ENDP
ALIGN 16
?GetExtraVertColourPtr@CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 288]
?GetExtraVertColourPtr@CCustomBuildingDNPipeline@@SAPEAEPEAURpGeometry@@@Z ENDP
ALIGN 16
?GetFxEnvScaleX@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 296]
?GetFxEnvScaleX@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleX@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 304]
?GetFxEnvScaleX@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleX@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 312]
?GetFxEnvScaleX@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleY@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 320]
?GetFxEnvScaleY@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleY@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 328]
?GetFxEnvScaleY@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvScaleY@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 336]
?GetFxEnvScaleY@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvShininess@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 344]
?GetFxEnvShininess@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvShininess@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 352]
?GetFxEnvShininess@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvShininess@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 360]
?GetFxEnvShininess@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTexture@CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 368]
?GetFxEnvTexture@CCustomBuildingDNPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTexture@CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 376]
?GetFxEnvTexture@CCustomBuildingPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTexture@CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 384]
?GetFxEnvTexture@CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclX@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 392]
?GetFxEnvTransSclX@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclX@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 400]
?GetFxEnvTransSclX@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclX@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 408]
?GetFxEnvTransSclX@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclY@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 416]
?GetFxEnvTransSclY@CCustomBuildingDNPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclY@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 424]
?GetFxEnvTransSclY@CCustomBuildingPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxEnvTransSclY@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 432]
?GetFxEnvTransSclY@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 440]
?GetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAMPEAURpMaterial@@@Z ENDP
ALIGN 16
?GetFxSpecTexture@CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 448]
?GetFxSpecTexture@CCustomCarEnvMapPipeline@@SAPEAURwTexture@@PEAURpMaterial@@@Z ENDP
ALIGN 16
?RegisterPlugin@CCustomCarEnvMapPipeline@@SAHXZ PROC
	jmp qword ptr [PortRenderSetSlots + 456]
?RegisterPlugin@CCustomCarEnvMapPipeline@@SAHXZ ENDP
ALIGN 16
?RenderHorizon@CClouds@@SAXXZ PROC
	jmp qword ptr [PortRenderSetSlots + 464]
?RenderHorizon@CClouds@@SAXXZ ENDP
ALIGN 16
?SetCustomEnvMapPipeAtomicDataDefaults@CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 472]
?SetCustomEnvMapPipeAtomicDataDefaults@CCustomCarEnvMapPipeline@@SAXPEAUCustomEnvMapPipeAtomicData@@@Z ENDP
ALIGN 16
?SetCustomEnvMapPipeMaterialDataDefaults@CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 480]
?SetCustomEnvMapPipeMaterialDataDefaults@CCustomCarEnvMapPipeline@@CAXPEAUCustomEnvMapPipeMaterialData@@@Z ENDP
ALIGN 16
?SetFxEnvScale@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z PROC
	jmp qword ptr [PortRenderSetSlots + 488]
?SetFxEnvScale@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvScale@CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z PROC
	jmp qword ptr [PortRenderSetSlots + 496]
?SetFxEnvScale@CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvScale@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z PROC
	jmp qword ptr [PortRenderSetSlots + 504]
?SetFxEnvScale@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvShininess@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z PROC
	jmp qword ptr [PortRenderSetSlots + 512]
?SetFxEnvShininess@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxEnvShininess@CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z PROC
	jmp qword ptr [PortRenderSetSlots + 520]
?SetFxEnvShininess@CCustomBuildingPipeline@@SAXPEAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxEnvShininess@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z PROC
	jmp qword ptr [PortRenderSetSlots + 528]
?SetFxEnvShininess@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxEnvTexture@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 536]
?SetFxEnvTexture@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z ENDP
ALIGN 16
?SetFxEnvTexture@CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 544]
?SetFxEnvTexture@CCustomBuildingPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z ENDP
ALIGN 16
?SetFxEnvTexture@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 552]
?SetFxEnvTexture@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z ENDP
ALIGN 16
?SetFxEnvTransScl@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z PROC
	jmp qword ptr [PortRenderSetSlots + 560]
?SetFxEnvTransScl@CCustomBuildingDNPipeline@@SAXPEAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvTransScl@CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z PROC
	jmp qword ptr [PortRenderSetSlots + 568]
?SetFxEnvTransScl@CCustomBuildingPipeline@@SAXPEAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxEnvTransScl@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z PROC
	jmp qword ptr [PortRenderSetSlots + 576]
?SetFxEnvTransScl@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@MM@Z ENDP
ALIGN 16
?SetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z PROC
	jmp qword ptr [PortRenderSetSlots + 584]
?SetFxSpecSpecularity@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@M@Z ENDP
ALIGN 16
?SetFxSpecTexture@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 592]
?SetFxSpecTexture@CCustomCarEnvMapPipeline@@SAXPEAURpMaterial@@PEAURwTexture@@@Z ENDP
ALIGN 16
?UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z PROC
	jmp qword ptr [PortRenderSetSlots + 600]
?UpdateAtomicPrelitColours@@YAXPEAURpAtomic@@M@Z ENDP
ALIGN 16
?UpdateDNWorkingIndex@@YAXI@Z PROC
	jmp qword ptr [PortRenderSetSlots + 608]
?UpdateDNWorkingIndex@@YAXI@Z ENDP
ALIGN 16
?UsesThisPipeline@CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z PROC
	jmp qword ptr [PortRenderSetSlots + 616]
?UsesThisPipeline@CCustomBuildingDNPipeline@@SAHPEAURpAtomic@@@Z ENDP
ALIGN 16
?nvc@@YAXPEAURpAtomic@@H@Z PROC
	jmp qword ptr [PortRenderSetSlots + 624]
?nvc@@YAXPEAURpAtomic@@H@Z ENDP
ALIGN 16
?nvcClump@@YAXPEAURpClump@@H@Z PROC
	jmp qword ptr [PortRenderSetSlots + 632]
?nvcClump@@YAXPEAURpClump@@H@Z ENDP
ALIGN 16
?pluginEnvAtmConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 640]
?pluginEnvAtmConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginEnvAtmCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 648]
?pluginEnvAtmCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z ENDP
ALIGN 16
?pluginEnvAtmDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 656]
?pluginEnvAtmDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginEnvMatConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 664]
?pluginEnvMatConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginEnvMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 672]
?pluginEnvMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z ENDP
ALIGN 16
?pluginEnvMatDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 680]
?pluginEnvMatDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginEnvMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 688]
?pluginEnvMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPEBXHH@Z ENDP
ALIGN 16
?pluginEnvMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 696]
?pluginEnvMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z ENDP
ALIGN 16
?pluginEnvMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 704]
?pluginEnvMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourConstructorCB@CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 712]
?pluginExtraVertColourConstructorCB@CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourDestructorCB@CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 720]
?pluginExtraVertColourDestructorCB@CCustomBuildingDNPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourStreamGetSizeCB@CCustomBuildingDNPipeline@@CAHPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 728]
?pluginExtraVertColourStreamGetSizeCB@CCustomBuildingDNPipeline@@CAHPEBXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourStreamReadCB@CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 736]
?pluginExtraVertColourStreamReadCB@CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z ENDP
ALIGN 16
?pluginExtraVertColourStreamWriteCB@CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 744]
?pluginExtraVertColourStreamWriteCB@CCustomBuildingDNPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z ENDP
ALIGN 16
?pluginSpecMatConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 752]
?pluginSpecMatConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginSpecMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 760]
?pluginSpecMatCopyConstructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXPEBXHH@Z ENDP
ALIGN 16
?pluginSpecMatDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 768]
?pluginSpecMatDestructorCB@CCustomCarEnvMapPipeline@@CAPEAXPEAXHH@Z ENDP
ALIGN 16
?pluginSpecMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 776]
?pluginSpecMatStreamGetSizeCB@CCustomCarEnvMapPipeline@@CAHPEBXHH@Z ENDP
ALIGN 16
?pluginSpecMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 784]
?pluginSpecMatStreamReadCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEAXHH@Z ENDP
ALIGN 16
?pluginSpecMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z PROC
	jmp qword ptr [PortRenderSetSlots + 792]
?pluginSpecMatStreamWriteCB@CCustomCarEnvMapPipeline@@CAPEAURwStream@@PEAU2@HPEBXHH@Z ENDP
ALIGN 16
RpAnisotGetMaxSupportedMaxAnisotropy PROC
	jmp qword ptr [PortRenderSetSlots + 800]
RpAnisotGetMaxSupportedMaxAnisotropy ENDP
ALIGN 16
RpAnisotPluginAttach PROC
	jmp qword ptr [PortRenderSetSlots + 808]
RpAnisotPluginAttach ENDP
ALIGN 16
RpAnisotTextureGetMaxAnisotropy PROC
	jmp qword ptr [PortRenderSetSlots + 816]
RpAnisotTextureGetMaxAnisotropy ENDP
ALIGN 16
RpAnisotTextureSetMaxAnisotropy PROC
	jmp qword ptr [PortRenderSetSlots + 824]
RpAnisotTextureSetMaxAnisotropy ENDP
ALIGN 16
RwD3D9ChangeMultiSamplingLevels PROC
	jmp qword ptr [PortRenderSetSlots + 832]
RwD3D9ChangeMultiSamplingLevels ENDP
ALIGN 16
RwD3D9ChangeVideoMode PROC
	jmp qword ptr [PortRenderSetSlots + 840]
RwD3D9ChangeVideoMode ENDP
ALIGN 16
RwD3D9DeviceSupportsDXTTexture PROC
	jmp qword ptr [PortRenderSetSlots + 848]
RwD3D9DeviceSupportsDXTTexture ENDP
ALIGN 16
RwD3D9EngineGetMaxMultiSamplingLevels PROC
	jmp qword ptr [PortRenderSetSlots + 856]
RwD3D9EngineGetMaxMultiSamplingLevels ENDP
ALIGN 16
RwD3D9EngineSetMultiSamplingLevels PROC
	jmp qword ptr [PortRenderSetSlots + 864]
RwD3D9EngineSetMultiSamplingLevels ENDP
ALIGN 16
RwD3D9EngineSetRefreshRate PROC
	jmp qword ptr [PortRenderSetSlots + 872]
RwD3D9EngineSetRefreshRate ENDP
ALIGN 16
RwD3D9GetCurrentD3DDevice PROC
	jmp qword ptr [PortRenderSetSlots + 880]
RwD3D9GetCurrentD3DDevice ENDP
ALIGN 16
RwD3D9SetRenderState PROC
	jmp qword ptr [PortRenderSetSlots + 888]
RwD3D9SetRenderState ENDP
ALIGN 16
RwD3D9SetStencilClear PROC
	jmp qword ptr [PortRenderSetSlots + 896]
RwD3D9SetStencilClear ENDP
ALIGN 16
RxNodeDefinitionGetD3D9AtomicAllInOne PROC
	jmp qword ptr [PortRenderSetSlots + 904]
RxNodeDefinitionGetD3D9AtomicAllInOne ENDP
ALIGN 16
RxNodeDefinitionGetD3D9ImmInstance PROC
	jmp qword ptr [PortRenderSetSlots + 912]
RxNodeDefinitionGetD3D9ImmInstance ENDP
ALIGN 16
RxNodeDefinitionGetD3D9SubmitNoLight PROC
	jmp qword ptr [PortRenderSetSlots + 920]
RxNodeDefinitionGetD3D9SubmitNoLight ENDP
ALIGN 16
RxNodeDefinitionGetD3D9WorldSectorAllInOne PROC
	jmp qword ptr [PortRenderSetSlots + 928]
RxNodeDefinitionGetD3D9WorldSectorAllInOne ENDP
ALIGN 16
_rpD3D9LightPluginAttach PROC
	jmp qword ptr [PortRenderSetSlots + 936]
_rpD3D9LightPluginAttach ENDP
ALIGN 16
_rpD3D9VertexShaderCacheOpen PROC
	jmp qword ptr [PortRenderSetSlots + 944]
_rpD3D9VertexShaderCacheOpen ENDP
ALIGN 16
_rpD3D9VertexShaderCachePurge PROC
	jmp qword ptr [PortRenderSetSlots + 952]
_rpD3D9VertexShaderCachePurge ENDP
ALIGN 16
_rpGeometryNativeRead PROC
	jmp qword ptr [PortRenderSetSlots + 960]
_rpGeometryNativeRead ENDP
ALIGN 16
_rpGeometryNativeSize PROC
	jmp qword ptr [PortRenderSetSlots + 968]
_rpGeometryNativeSize ENDP
ALIGN 16
_rpGeometryNativeWrite PROC
	jmp qword ptr [PortRenderSetSlots + 976]
_rpGeometryNativeWrite ENDP
ALIGN 16
_rpMatFXPipelineAtomicSetup PROC
	jmp qword ptr [PortRenderSetSlots + 984]
_rpMatFXPipelineAtomicSetup ENDP
ALIGN 16
_rpMatFXPipelineWorldSectorSetup PROC
	jmp qword ptr [PortRenderSetSlots + 992]
_rpMatFXPipelineWorldSectorSetup ENDP
ALIGN 16
_rpMatFXPipelinesCreate PROC
	jmp qword ptr [PortRenderSetSlots + 1000]
_rpMatFXPipelinesCreate ENDP
ALIGN 16
_rpMatFXPipelinesDestroy PROC
	jmp qword ptr [PortRenderSetSlots + 1008]
_rpMatFXPipelinesDestroy ENDP
ALIGN 16
_rpMatFXSetupBumpMapTexture PROC
	jmp qword ptr [PortRenderSetSlots + 1016]
_rpMatFXSetupBumpMapTexture ENDP
ALIGN 16
_rpMatFXSetupDualRenderState PROC
	jmp qword ptr [PortRenderSetSlots + 1024]
_rpMatFXSetupDualRenderState ENDP
ALIGN 16
_rpSkinD3D9CreatePlainPipe PROC
	jmp qword ptr [PortRenderSetSlots + 1032]
_rpSkinD3D9CreatePlainPipe ENDP
ALIGN 16
_rpSkinDeinitialize PROC
	jmp qword ptr [PortRenderSetSlots + 1040]
_rpSkinDeinitialize ENDP
ALIGN 16
_rpSkinGeometryNativeRead PROC
	jmp qword ptr [PortRenderSetSlots + 1048]
_rpSkinGeometryNativeRead ENDP
ALIGN 16
_rpSkinGeometryNativeSize PROC
	jmp qword ptr [PortRenderSetSlots + 1056]
_rpSkinGeometryNativeSize ENDP
ALIGN 16
_rpSkinGeometryNativeWrite PROC
	jmp qword ptr [PortRenderSetSlots + 1064]
_rpSkinGeometryNativeWrite ENDP
ALIGN 16
_rpSkinInitialize PROC
	jmp qword ptr [PortRenderSetSlots + 1072]
_rpSkinInitialize ENDP
ALIGN 16
_rpSkinPipelinesDestroy PROC
	jmp qword ptr [PortRenderSetSlots + 1080]
_rpSkinPipelinesDestroy ENDP
ALIGN 16
_rpWorldSectorNativeRead PROC
	jmp qword ptr [PortRenderSetSlots + 1088]
_rpWorldSectorNativeRead ENDP
ALIGN 16
_rpWorldSectorNativeSize PROC
	jmp qword ptr [PortRenderSetSlots + 1096]
_rpWorldSectorNativeSize ENDP
ALIGN 16
_rpWorldSectorNativeWrite PROC
	jmp qword ptr [PortRenderSetSlots + 1104]
_rpWorldSectorNativeWrite ENDP
ALIGN 16
_rwD3D9DeviceGetRestoreCallback PROC
	jmp qword ptr [PortRenderSetSlots + 1112]
_rwD3D9DeviceGetRestoreCallback ENDP
ALIGN 16
_rwD3D9DeviceSetRestoreCallback PROC
	jmp qword ptr [PortRenderSetSlots + 1120]
_rwD3D9DeviceSetRestoreCallback ENDP
ALIGN 16
_rwD3D9Im3DRenderClose PROC
	jmp qword ptr [PortRenderSetSlots + 1128]
_rwD3D9Im3DRenderClose ENDP
ALIGN 16
_rwD3D9Im3DRenderOpen PROC
	jmp qword ptr [PortRenderSetSlots + 1136]
_rwD3D9Im3DRenderOpen ENDP
ALIGN 16
_rwD3D9LightsClose PROC
	jmp qword ptr [PortRenderSetSlots + 1144]
_rwD3D9LightsClose ENDP
ALIGN 16
_rwD3D9LightsOpen PROC
	jmp qword ptr [PortRenderSetSlots + 1152]
_rwD3D9LightsOpen ENDP
ALIGN 16
_rwDeviceGetHandle PROC
	jmp qword ptr [PortRenderSetSlots + 1160]
_rwDeviceGetHandle ENDP
ALIGN 16
_rwDeviceRegisterPlugin PROC
	jmp qword ptr [PortRenderSetSlots + 1168]
_rwDeviceRegisterPlugin ENDP

END

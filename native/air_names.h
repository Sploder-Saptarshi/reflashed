// Names for what is defined in Adobe's code, or replaced here, in place of the C++ symbols:
//
//   CorePlayer::GotoFrame(int)  is  CorePlayer_GotoFrame, for the linker _ZN10CorePlayer9GotoFrameEi
//
// The first argument of a method is its object; that of a function with a structure as its result, where to
// put that. Constructors are Class_construct, destructors Class_destroy (constructBase, destroyBase: of a
// base class), and Class_vtable is the table of virtual functions. Include this last. Its uses say which
// types the arguments have in C: objects are mostly void *, or an int where only fields are read.

#pragma once

// clang-format off

// _AvmAssertMsg(int, const char*)
#define _AvmAssertMsg _ZN7avmplus13_AvmAssertMsgEiPKc

// AccelerometerClass::get_isSupported()
#define AccelerometerClass_get_isSupported _ZN7avmplus18AccelerometerClass15get_isSupportedEv

// ActionScriptStack::CheckCapacity(unsigned int)
#define ActionScriptStack_CheckCapacity _ZN17ActionScriptStack13CheckCapacityEj
// ActionScriptStack::Pop(bool*)
#define ActionScriptStack_Pop _ZN17ActionScriptStack3PopEPb
// ActionScriptStack::Push(ScriptAtom const&)
#define ActionScriptStack_Push _ZN17ActionScriptStack4PushERK10ScriptAtom

// ArrayObject::getLength() const
#define ArrayObject_getLength _ZNK7avmplus11ArrayObject9getLengthEv
// ArrayObject::getUintProperty(unsigned int) const
#define ArrayObject_getUintProperty _ZNK7avmplus11ArrayObject15getUintPropertyEj

// FlashVideo::AsyncAVDecoder::GetCapabilities(FlashVideo::VideoClassFactory*, FlashVideo::IVideoDecoder::Capabilities&)
#define AsyncAVDecoder_GetCapabilities _ZN10FlashVideo14AsyncAVDecoder15GetCapabilitiesEPNS_17VideoClassFactoryERNS_13IVideoDecoder12CapabilitiesE
// FlashVideo::AsyncAVDecoder::GetVideoFrame(int, FlashVideo::VideoFrame&, bool)
#define AsyncAVDecoder_GetVideoFrame _ZN10FlashVideo14AsyncAVDecoder13GetVideoFrameEiRNS_10VideoFrameEb
// FlashVideo::AsyncAVDecoder::StaticAudioThreadStartProc(void*)
#define AsyncAVDecoder_StaticAudioThreadStartProc _ZN10FlashVideo14AsyncAVDecoder26StaticAudioThreadStartProcEPv
// FlashVideo::AsyncAVDecoder::StaticVideoThreadStartProc(void*)
#define AsyncAVDecoder_StaticVideoThreadStartProc _ZN10FlashVideo14AsyncAVDecoder26StaticVideoThreadStartProcEPv

// AudioDeviceManagerClass::createInstanceProc(ClassClosure*)
#define AudioDeviceManagerClass_createInstanceProc _ZN7avmplus23AudioDeviceManagerClass18createInstanceProcEPNS_12ClassClosureE

// AvmCore::atomWriteBarrier(MMgc::GC*, const void*, int*, int)
#define AvmCore_atomWriteBarrier _ZN7avmplus7AvmCore16atomWriteBarrierEPN4MMgc2GCEPKvPii
// AvmCore::internStringUTF8(const char*, int, bool, bool)
#define AvmCore_internStringUTF8 _ZN7avmplus7AvmCore16internStringUTF8EPKcibb
// AvmCore::newConstantStringLatin1(const char*)
#define AvmCore_newConstantStringLatin1 _ZN7avmplus7AvmCore23newConstantStringLatin1EPKc
// AvmCore::newStringUTF8(const char*, int, bool)
#define AvmCore_newStringUTF8 _ZN7avmplus7AvmCore13newStringUTF8EPKcib
// AvmCore::toErrorString(const char*)
#define AvmCore_toErrorString _ZN7avmplus7AvmCore13toErrorStringEPKc

// BackgroundThread::BackgroundThread()
#define BackgroundThread_construct _ZN16BackgroundThreadC1Ev
// BackgroundThread::BackgroundThread()
#define BackgroundThread_constructBase _ZN16BackgroundThreadC2Ev
// BackgroundThread::~BackgroundThread()
#define BackgroundThread_destroy _ZN16BackgroundThreadD1Ev
// BackgroundThread::~BackgroundThread()
#define BackgroundThread_destroyBase _ZN16BackgroundThreadD2Ev
// BackgroundThread::DispatchJob(ThreadTaskId, void*)
#define BackgroundThread_DispatchJob _ZN16BackgroundThread11DispatchJobE12ThreadTaskIdPv
// BackgroundThread::WaitForCompletion()
#define BackgroundThread_WaitForCompletion _ZN16BackgroundThread17WaitForCompletionEv

// BitmapDataObject::get_height()
#define BitmapDataObject_get_height _ZN7avmplus16BitmapDataObject10get_heightEv
// BitmapDataObject::get_width()
#define BitmapDataObject_get_width _ZN7avmplus16BitmapDataObject9get_widthEv
// BitmapDataObject::getPixel32(int, int)
#define BitmapDataObject_getPixel32 _ZN7avmplus16BitmapDataObject10getPixel32Eii

// BlendStack::GetColorMap(CRaster*, int*)
#define BlendStack_GetColorMap _ZN10BlendStack11GetColorMapEP7CRasterPi

// BrowseInfo::RunShowFilePickerThread(void*)
#define BrowseInfo_RunShowFilePickerThread _ZN10BrowseInfo23RunShowFilePickerThreadEPv

// CameraInstanceManager::DefaultChanged()
#define CameraInstanceManager_DefaultChanged _ZN21CameraInstanceManager14DefaultChangedEv
// CameraInstanceManager::GetCamera(ScriptAtom&)
#define CameraInstanceManager_GetCamera _ZN21CameraInstanceManager9GetCameraER10ScriptAtom
// CameraInstanceManager::PrivacyChanged()
#define CameraInstanceManager_PrivacyChanged _ZN21CameraInstanceManager14PrivacyChangedEv

// ClassClosure::construct_native(ScriptObject* (*)(ClassClosure*), int, int*)
#define ClassClosure_construct_native _ZN7avmplus12ClassClosure16construct_nativeEPFPNS_12ScriptObjectEPS0_EiPi
// ClassClosure::createVanillaPrototype()
#define ClassClosure_createVanillaPrototype _ZN7avmplus12ClassClosure22createVanillaPrototypeEv
// ClassClosure::initPrototypeConstructor()
#define ClassClosure_initPrototypeConstructor _ZN7avmplus12ClassClosure24initPrototypeConstructorEv
// ClassClosure::throwError(int, String*, String*, String*)
#define ClassClosure_throwError _ZN7avmplus12ClassClosure10throwErrorEiPNS_6StringES2_S2_

// ClassManifestBase::lazyInitClass(unsigned int)
#define ClassManifestBase_lazyInitClass _ZN7avmplus17ClassManifestBase13lazyInitClassEj

// ClipboardClass::get_generalClipboard()
#define ClipboardClass_get_generalClipboard _ZN7avmplus14ClipboardClass20get_generalClipboardEv
// ClipboardClass::preCreateInstanceCheck(ClassClosure*)
#define ClipboardClass_preCreateInstanceCheck _ZN7avmplus14ClipboardClass22preCreateInstanceCheckEPNS_12ClassClosureE

// ClipboardObject::get_supportsFilePromise()
#define ClipboardObject_get_supportsFilePromise _ZN7avmplus15ClipboardObject23get_supportsFilePromiseEv

// ColorMatrixFilter::PerformFilterThread(Canvas*, SRECT const&, Canvas*, SRECT const&, SRECT const&, double*, Canvas*,
// SRECT const*)
#define ColorMatrixFilter_PerformFilterThread _ZN17ColorMatrixFilter19PerformFilterThreadEP6CanvasRK5SRECTS1_S4_S4_PdS1_PS3_

// Context3D::OpenGLES2Context3D::OpenGLES2Context3D(OpenGLES2DisplayContext*, int)
#define Context3D_OpenGLES2Context3D_constructBase _ZN9Context3D18OpenGLES2Context3DC2EP23OpenGLES2DisplayContexti
// Context3D::OpenGLES2Context3D::~OpenGLES2Context3D()
#define Context3D_OpenGLES2Context3D_destroyBase _ZN9Context3D18OpenGLES2Context3DD2Ev
// Context3D::OpenGLES2Context3D::Detach(Context3D::RenderStageOpenGL*)
#define Context3D_OpenGLES2Context3D_Detach _ZN9Context3D18OpenGLES2Context3D6DetachEPNS_17RenderStageOpenGLE
// non-virtual thunk to Context3D::OpenGLES2Context3D::Detach(Context3D::RenderStageOpenGL*)
#define Context3D_OpenGLES2Context3D_Detach_thunk _ZThn204_N9Context3D18OpenGLES2Context3D6DetachEPNS_17RenderStageOpenGLE
// Context3D::OpenGLES2Context3D::StartGLRendering(bool)
#define Context3D_OpenGLES2Context3D_StartGLRendering _ZN9Context3D18OpenGLES2Context3D16StartGLRenderingEb
// Context3D::OpenGLES2Context3D::UsePrimaryDisplayContextFramebuffer() const
#define Context3D_OpenGLES2Context3D_UsePrimaryDisplayContextFramebuffer _ZNK9Context3D18OpenGLES2Context3D35UsePrimaryDisplayContextFramebufferEv
// non-virtual thunk to Context3D::OpenGLES2Context3D::UsePrimaryDisplayContextFramebuffer() const
#define Context3D_OpenGLES2Context3D_UsePrimaryDisplayContextFramebuffer_thunk _ZThn204_NK9Context3D18OpenGLES2Context3D35UsePrimaryDisplayContextFramebufferEv

// Context3DObject::configureBackBufferInternal()
#define Context3DObject_configureBackBufferInternal _ZN7avmplus15Context3DObject27configureBackBufferInternalEv
// Context3DObject::dispose(bool)
#define Context3DObject_dispose _ZN7avmplus15Context3DObject7disposeEb

// vtable for ContextMenuItemObject
#define ContextMenuItemObject_vtable _ZTVN7avmplus21ContextMenuItemObjectE

// ContextMenuObject::get_builtInItems()
#define ContextMenuObject_get_builtInItems _ZN7avmplus17ContextMenuObject16get_builtInItemsEv
// vtable for ContextMenuObject
#define ContextMenuObject_vtable _ZTVN7avmplus17ContextMenuObjectE

// ConvolutionFilter::PerformCoreFilter(Canvas*, SRECT const&, Canvas*, SRECT const&, SRECT const&)
#define ConvolutionFilter_PerformCoreFilter _ZN17ConvolutionFilter17PerformCoreFilterEP6CanvasRK5SRECTS1_S4_S4_

// Copy12x12_C(unsigned const char*, unsigned char*, unsigned int)
#define Copy12x12_C _Z11Copy12x12_CPKhPhj

// CoreCamera::CoreCamera(const char*)
#define CoreCamera_construct _ZN10CoreCameraC1EPKc
// CoreCamera::Initialize(PlatformCamera*)
#define CoreCamera_Initialize _ZN10CoreCamera10InitializeEP14PlatformCamera
// CoreCamera::QueueFrame(bool)
#define CoreCamera_QueueFrame _ZN10CoreCamera10QueueFrameEb

// CoreGlobals::GetLocalEnforcement()
#define CoreGlobals_GetLocalEnforcement _ZN11CoreGlobals19GetLocalEnforcementEv

// CorePlayer::DoPlay(bool, bool)
#define CorePlayer_DoPlay _ZN10CorePlayer6DoPlayEbb

// CorePlayer::AddURLRequest(URLRequest*)
#define CorePlayer_AddURLRequest _ZN10CorePlayer13AddURLRequestEP10URLRequest
// CorePlayer::BlinkCursor()
#define CorePlayer_BlinkCursor _ZN10CorePlayer11BlinkCursorEv
// CorePlayer::CalcCorePlayerVersion() const
#define CorePlayer_CalcCorePlayerVersion _ZNK10CorePlayer21CalcCorePlayerVersionEv
// CorePlayer::CallFrame(ScriptThread ref, int)
#define CorePlayer_CallFrame _ZN10CorePlayer9CallFrameEN4MMgc5GCAPI5GCRefI12ScriptThreadEEi
// CorePlayer::DoActions(bool)
#define CorePlayer_DoActions _ZN10CorePlayer9DoActionsEb
// CorePlayer::DoCallFunction(ScriptObject ref, ScriptThread ref, const char*, int, bool, ScriptObject ref, unsigned
// int, CorePlayer::DoCallFunctionOption)
#define CorePlayer_DoCallFunction _ZN10CorePlayer14DoCallFunctionEN4MMgc5GCAPI5GCRefI12ScriptObjectEENS2_I12ScriptThreadEEPKcibS4_jNS_20DoCallFunctionOptionE
// CorePlayer::DoURLRequests(bool)
#define CorePlayer_DoURLRequests _ZN10CorePlayer13DoURLRequestsEb
// CorePlayer::FindTargetThread(ScriptThread ref, const char*, SecurityAccess, SecurityContext ref)
#define CorePlayer_FindTargetThread _ZN10CorePlayer16FindTargetThreadEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPKc14SecurityAccessNS2_I15SecurityContextEE
// CorePlayer::ForceActions(ScriptPlayer ref)
#define CorePlayer_ForceActions _ZN10CorePlayer12ForceActionsEN4MMgc5GCAPI5GCRefI12ScriptPlayerEE
// CorePlayer::GetAbsolutePageURL(CorePlayer::PageURL_t*, char**)
#define CorePlayer_GetAbsolutePageURL _ZN10CorePlayer18GetAbsolutePageURLEPNS_9PageURL_tEPPc
// CorePlayer::GetAllowNetworking()
#define CorePlayer_GetAllowNetworking _ZN10CorePlayer18GetAllowNetworkingEv
// CorePlayer::GetCustomContextMenuMouseTarget()
#define CorePlayer_GetCustomContextMenuMouseTarget _ZN10CorePlayer31GetCustomContextMenuMouseTargetEv
// CorePlayer::GetExternalInterfaceGlobalData()
#define CorePlayer_GetExternalInterfaceGlobalData _ZN10CorePlayer30GetExternalInterfaceGlobalDataEv
// CorePlayer::GetFocusedDisplayList()
#define CorePlayer_GetFocusedDisplayList _ZN10CorePlayer21GetFocusedDisplayListEv
// CorePlayer::GetFocusedSObject()
#define CorePlayer_GetFocusedSObject _ZN10CorePlayer17GetFocusedSObjectEv
// CorePlayer::GetFocusedView()
#define CorePlayer_GetFocusedView _ZN10CorePlayer14GetFocusedViewEv
// CorePlayer::GetFocusedWindow()
#define CorePlayer_GetFocusedWindow _ZN10CorePlayer16GetFocusedWindowEv
// CorePlayer::GetPropertyStr(ScriptThread ref, int)
#define CorePlayer_GetPropertyStr _ZN10CorePlayer14GetPropertyStrEN4MMgc5GCAPI5GCRefI12ScriptThreadEEi
// CorePlayer::GetRepairedSecurityContext()
#define CorePlayer_GetRepairedSecurityContext _ZN10CorePlayer26GetRepairedSecurityContextEv
// CorePlayer::GetTopWindowPageURL(CorePlayer::PageURL_t*, char**)
#define CorePlayer_GetTopWindowPageURL _ZN10CorePlayer19GetTopWindowPageURLEPNS_9PageURL_tEPPc
// CorePlayer::GetVariable(ScriptThread ref, char*)
#define CorePlayer_GetVariable _ZN10CorePlayer11GetVariableEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPc
// CorePlayer::GetVariable(MMgc::GCWeakRef ref, const char*, ScriptAtom&, unsigned int, ScriptObject ref*)
#define CorePlayer_GetVariableOf _ZN10CorePlayer11GetVariableEN4MMgc5GCAPI5GCRefINS0_9GCWeakRefEEEPKcR10ScriptAtomjPNS2_I12ScriptObjectEE
// CorePlayer::GetWeakRefForScriptObject(ScriptObject ref)
#define CorePlayer_GetWeakRefForScriptObject _ZN10CorePlayer25GetWeakRefForScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE
// CorePlayer::GotoFrame(int)
#define CorePlayer_GotoFrame _ZN10CorePlayer9GotoFrameEi
// CorePlayer::InvokeListenerScripts(const char*, const char*, ScriptAtom*, int, bool, bool, DisplayList ref)
#define CorePlayer_InvokeListenerScripts _ZN10CorePlayer21InvokeListenerScriptsEPKcS1_P10ScriptAtomibbN4MMgc5GCAPI5GCRefI11DisplayListEE
// CorePlayer::IsValidDepthStencil(bool) const
#define CorePlayer_IsValidDepthStencil _ZNK10CorePlayer19IsValidDepthStencilEb
// CorePlayer::LocalToGlobalBoundingBox(SObject ref, SRECT*, bool)
#define CorePlayer_LocalToGlobalBoundingBox _ZN10CorePlayer24LocalToGlobalBoundingBoxEN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTb
// CorePlayer::OutOfMemoryShutdown()
#define CorePlayer_OutOfMemoryShutdown _ZN10CorePlayer19OutOfMemoryShutdownEv
// CorePlayer::PopAndDiscard()
#define CorePlayer_PopAndDiscard _ZN10CorePlayer13PopAndDiscardEv
// CorePlayer::ProcessASyncMessages(int)
#define CorePlayer_ProcessASyncMessages _ZN10CorePlayer20ProcessASyncMessagesEi
// CorePlayer::PushScriptAtom(ScriptAtom const&)
#define CorePlayer_PushScriptAtom _ZN10CorePlayer14PushScriptAtomERK10ScriptAtom
// CorePlayer::ResolveBrowserURL(const char*, SecurityContext ref)
#define CorePlayer_ResolveBrowserURL _ZN10CorePlayer17ResolveBrowserURLEPKcN4MMgc5GCAPI5GCRefI15SecurityContextEE
// CorePlayer::SetFullScreenRect(SRECT)
#define CorePlayer_SetFullScreenRect _ZN10CorePlayer17SetFullScreenRectE5SRECT
// CorePlayer::ResolveURL2(const char*, SecurityContext ref, bool)
#define CorePlayer_ResolveURL2 _ZN10CorePlayer11ResolveURL2EPKcN4MMgc5GCAPI5GCRefI15SecurityContextEEb
// CorePlayer::SetAllowFullScreen(const char*)
#define CorePlayer_SetAllowFullScreen _ZN10CorePlayer18SetAllowFullScreenEPKc
// CorePlayer::SetAllowFullScreenInteractive(const char*)
#define CorePlayer_SetAllowFullScreenInteractive _ZN10CorePlayer29SetAllowFullScreenInteractiveEPKc
// CorePlayer::SetAllowNetworking(const char*)
#define CorePlayer_SetAllowNetworking _ZN10CorePlayer18SetAllowNetworkingEPKc
// CorePlayer::SetCustomContextMenuMouseTarget(DisplayObject ref)
#define CorePlayer_SetCustomContextMenuMouseTarget _ZN10CorePlayer31SetCustomContextMenuMouseTargetEN4MMgc5GCAPI5GCRefIN7avmplus13DisplayObjectEEE
// CorePlayer::SetOutboundScriptAccess(const char*)
#define CorePlayer_SetOutboundScriptAccess _ZN10CorePlayer23SetOutboundScriptAccessEPKc
// CorePlayer::SetPropertyStr(ScriptThread ref, int, char*)
#define CorePlayer_SetPropertyStr _ZN10CorePlayer14SetPropertyStrEN4MMgc5GCAPI5GCRefI12ScriptThreadEEiPc
// CorePlayer::SetContentsScaleFactor(float)
#define CorePlayer_SetContentsScaleFactor _ZN10CorePlayer22SetContentsScaleFactorEf
// CorePlayer::SetQualityStr(const char*)
#define CorePlayer_SetQualityStr _ZN10CorePlayer13SetQualityStrEPKc
// CorePlayer::SetVariable(ScriptThread ref, char*, char*)
#define CorePlayer_SetVariable _ZN10CorePlayer11SetVariableEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPcS5_
// CorePlayer::StrictValidateURLForNavigate(const char*, SecurityContext ref, bool)
#define CorePlayer_StrictValidateURLForNavigate _ZN10CorePlayer28StrictValidateURLForNavigateEPKcN4MMgc5GCAPI5GCRefI15SecurityContextEEb
// CorePlayer::ToBoolean(ScriptAtom const&)
#define CorePlayer_ToBoolean _ZN10CorePlayer9ToBooleanERK10ScriptAtom
// CorePlayer::ToFlashString(ScriptAtom const&, FlashString&)
#define CorePlayer_ToFlashString _ZN10CorePlayer13ToFlashStringERK10ScriptAtomR11FlashString
// CorePlayer::ToInt(ScriptAtom const&)
#define CorePlayer_ToInt _ZN10CorePlayer5ToIntERK10ScriptAtom
// CorePlayer::ToObject(ScriptAtom const&)
#define CorePlayer_ToObject _ZN10CorePlayer8ToObjectERK10ScriptAtom

// CRaster::Blt32Perspective(PerspectiveStepperLocal*, unsigned const char*, int, unsigned int, RGBI*, bool, bool,
// unsigned const char*)
#define CRaster_AddActive _ZN7CRaster9AddActiveEi

#define CRaster_Blt32Perspective _ZN7CRaster16Blt32PerspectiveEP23PerspectiveStepperLocalPKhijP4RGBIbbS3_
// CRaster::Blt32to32BA(BltInfo const&, SPOINT&, int, unsigned int*)
#define CRaster_Blt32to32BA _ZN7CRaster11Blt32to32BAERK7BltInfoR6SPOINTiPj
// CRaster::Blt8toI(BltInfo const&, SPOINT&, int, RGBI*)
#define CRaster_Blt8toI _ZN7CRaster7Blt8toIERK7BltInfoR6SPOINTiP4RGBI
// CRaster::Blt32toI(BltInfo const&, SPOINT&, int, RGBI*)
#define CRaster_Blt32toI _ZN7CRaster8Blt32toIERK7BltInfoR6SPOINTiP4RGBI
// CRaster::Blt32toIBA(BltInfo const&, SPOINT&, int, RGBI*)
#define CRaster_Blt32toIBA _ZN7CRaster10Blt32toIBAERK7BltInfoR6SPOINTiP4RGBI
// CRaster::BltCodecto32(BltInfo const&, SPOINT&, int, unsigned int*)
#define CRaster_BltCodecto32 _ZN7CRaster12BltCodecto32ERK7BltInfoR6SPOINTiPj
// CRaster::BuildFocalRadialGradientSlab(RColor const*, int, int, RGBI*)
#define CRaster_BuildFocalRadialGradientSlab _ZN7CRaster28BuildFocalRadialGradientSlabEPK6RColoriiP4RGBI
// CRaster::BuildRadialGradientSlab(RColor const*, int, int, RGBI*)
#define CRaster_BuildRadialGradientSlab _ZN7CRaster23BuildRadialGradientSlabEPK6RColoriiP4RGBI
// CRaster::CalcGradientPixel(RColor*, int)
#define CRaster_CalcGradientPixel _ZN7CRaster17CalcGradientPixelEP6RColori
// CRaster::CompositeSlab(int, int, RColor**, int)
#define CRaster_CompositeSlab _ZN7CRaster13CompositeSlabEiiPP6RColori
// CRaster::CompositeSolidSlab(RColor const*, int, int, RGBI*)
#define CRaster_CompositeSolidSlab _ZN7CRaster18CompositeSolidSlabEPK6RColoriiP4RGBI
// CRaster::DrawRGBAPixel(int, RGBI const*)
#define CRaster_DrawRGBAPixel _ZN7CRaster13DrawRGBAPixelEiPK4RGBI
// CRaster::DrawRGBASlab(int, int, RGBI const*)
#define CRaster_DrawRGBASlab _ZN7CRaster12DrawRGBASlabEiiPK4RGBI
// CRaster::DrawRGBSlab32(CRaster*, int, int, RGBI const*, bool)
#define CRaster_DrawRGBSlab32 _ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb
// CRaster::fixedMatrixTransformPoint
#define CRaster_fixedMatrixTransformPoint _ZN7CRaster25fixedMatrixTransformPointE
// CRaster::GetBackground32(CRaster*, int, int, RGBI*)
#define CRaster_GetBackground32 _ZN7CRaster15GetBackground32EPS_iiP4RGBI
// CRaster::PaintAARuns()
#define CRaster_PaintAARuns _ZN7CRaster11PaintAARunsEv
// CRaster::PaintActive()
#define CRaster_PaintActive _ZN7CRaster11PaintActiveEv
// CRaster::PaintBitsThread(int, int, int)
#define CRaster_PaintBitsThread _ZN7CRaster15PaintBitsThreadEiii
// CRaster::PaintSlab(int)
#define CRaster_PaintSlab _ZN7CRaster9PaintSlabEi
// CRaster::SetYCoord(int)
#define CRaster_SetYCoord _ZN7CRaster9SetYCoordEi

#define CRaster_SortActive _ZN7CRaster10SortActiveEv

// CSoundDecomp::createFilter(double, double, int)
#define CSoundDecomp_createFilter _ZN12CSoundDecomp12createFilterEddi
// CSoundDecomp::~CSoundDecomp()
#define CSoundDecomp_destroyBase _ZN12CSoundDecompD2Ev
// CSoundDecomp::filter(float const*, float&, float&)
#define CSoundDecomp_filter _ZN12CSoundDecomp6filterEPKfRfS2_
// CSoundDecomp::GetResamplePhase(int) const
#define CSoundDecomp_GetResamplePhase _ZNK12CSoundDecomp16GetResamplePhaseEi
// vtable for CSoundDecomp
#define CSoundDecomp_vtable _ZTV12CSoundDecomp

// CTAccelerometerEventSource::IsMuted()
#define CTAccelerometerEventSource_IsMuted _ZN26CTAccelerometerEventSource7IsMutedEv

// CTMicrophoneManager::GetCountImpl()
#define CTMicrophoneManager_GetCountImpl _ZN19CTMicrophoneManager12GetCountImplEv
// CTMicrophoneManager::GetDefaultImpl(CorePlayer*)
#define CTMicrophoneManager_GetDefaultImpl _ZN19CTMicrophoneManager14GetDefaultImplEP10CorePlayer
// CTMicrophoneManager::GetNameImpl(CorePlayer*, int, ScriptAtom*)
#define CTMicrophoneManager_GetNameImpl _ZN19CTMicrophoneManager11GetNameImplEP10CorePlayeriP10ScriptAtom
// CTMicrophoneManager::GetNameUTF8Impl(int)
#define CTMicrophoneManager_GetNameUTF8Impl _ZN19CTMicrophoneManager15GetNameUTF8ImplEi

// CTPlayer::Activate(bool)
#define CTPlayer_Activate _ZN8CTPlayer8ActivateEb
// CTPlayer::AddCallback(const char*)
#define CTPlayer_AddCallback _ZN8CTPlayer11AddCallbackEPKc
// CTPlayer::AskToKillScriptImpl(View ref)
#define CTPlayer_AskToKillScriptImpl _ZN8CTPlayer19AskToKillScriptImplEN4MMgc5GCAPI5GCRefIN10coreplayer4ViewEEE
// CTPlayer::CallOut(const char*)
#define CTPlayer_CallOut _ZN8CTPlayer7CallOutEPKc
// CTPlayer::CreateContext3DRenderStage(View*, Context3D::RenderStage::RenderMode, Context3D::RenderStage::Profile,
// bool&, int)
#define CTPlayer_CreateContext3DRenderStage _ZN8CTPlayer26CreateContext3DRenderStageEPN10coreplayer4ViewEN9Context3D11RenderStage10RenderModeENS4_7ProfileERbi
// CTPlayer::DisplayFileChooserImpl()
#define CTPlayer_DisplayFileChooserImpl _ZN8CTPlayer22DisplayFileChooserImplEv
// CTPlayer::DisplayFileSaveDialogImpl()
#define CTPlayer_DisplayFileSaveDialogImpl _ZN8CTPlayer25DisplayFileSaveDialogImplEv
// CTPlayer::DoNavigateToURLImpl(URLRequest*)
#define CTPlayer_DoNavigateToURLImpl _ZN8CTPlayer19DoNavigateToURLImplEP10URLRequest
// CTPlayer::EvalJS(const char*)
#define CTPlayer_EvalJS _ZN8CTPlayer6EvalJSEPKc
// CTPlayer::GetCapabilities(int, const char*&, unsigned int&, unsigned int&, const char*&, unsigned int&, FlashString&,
// const char*&, unsigned int&, const char*&, bool&, bool&, bool&, unsigned int&)
#define CTPlayer_GetCapabilities _ZN8CTPlayer15GetCapabilitiesEiRPKcRjS3_S2_S3_R11FlashStringS2_S3_S2_RbS6_S6_S3_
// CTPlayer::GetFlashVarsString() const
#define CTPlayer_GetFlashVarsString _ZNK8CTPlayer18GetFlashVarsStringEv
// CTPlayer::GetMaxTouchPoints()
#define CTPlayer_GetMaxTouchPoints _ZN8CTPlayer17GetMaxTouchPointsEv
// CTPlayer::GetMultitouchCapabilities()
#define CTPlayer_GetMultitouchCapabilities _ZN8CTPlayer25GetMultitouchCapabilitiesEv
// CTPlayer::GetOSLanguage()
#define CTPlayer_GetOSLanguage _ZN8CTPlayer13GetOSLanguageEv
// CTPlayer::GetUseFilePickerThreadImpl()
#define CTPlayer_GetUseFilePickerThreadImpl _ZN8CTPlayer26GetUseFilePickerThreadImplEv
// CTPlayer::HaveHostFocusImpl()
#define CTPlayer_HaveHostFocusImpl _ZN8CTPlayer17HaveHostFocusImplEv
// CTPlayer::IsKeyDown(int, bool)
#define CTPlayer_IsKeyDown _ZN8CTPlayer9IsKeyDownEib
// CTPlayer::IsKeyToggled(int, bool)
#define CTPlayer_IsKeyToggled _ZN8CTPlayer12IsKeyToggledEib
// CTPlayer::ParseFileChooserResultImpl(FileChooserType, ScriptAtom&, SecurityContext ref, bool)
#define CTPlayer_ParseFileChooserResultImpl _ZN8CTPlayer26ParseFileChooserResultImplE15FileChooserTypeR10ScriptAtomN4MMgc5GCAPI5GCRefI15SecurityContextEEb
// CTPlayer::ParseFileSaveDialogResultImpl()
#define CTPlayer_ParseFileSaveDialogResultImpl _ZN8CTPlayer29ParseFileSaveDialogResultImplEv
// CTPlayer::PlatformFSCommand(const char*, const char*, bool)
#define CTPlayer_PlatformFSCommand _ZN8CTPlayer17PlatformFSCommandEPKcS1_b
// CTPlayer::PrepareForFileChooserImpl(FileChooserType, bool, SecurityContext ref, FlashString*, FlashString*,
// FlashString*)
#define CTPlayer_PrepareForFileChooserImpl _ZN8CTPlayer25PrepareForFileChooserImplE15FileChooserTypebN4MMgc5GCAPI5GCRefI15SecurityContextEEP11FlashStringS7_S7_
// CTPlayer::PrepareForFileSaveDialogImpl(SecurityContext ref, const char*, FlashString*, FlashString*)
#define CTPlayer_PrepareForFileSaveDialogImpl _ZN8CTPlayer28PrepareForFileSaveDialogImplEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKcP11FlashStringS8_
// CTPlayer::SetFullScreen(bool, View*)
#define CTPlayer_SetFullScreen _ZN8CTPlayer13SetFullScreenEbPN10coreplayer4ViewE
// CTPlayer::SupportsCursor()
#define CTPlayer_SupportsCursor _ZN8CTPlayer14SupportsCursorEv
// CTPlayer::UpdateCursorImpl(WindowCursorType)
#define CTPlayer_UpdateCursorImpl _ZN8CTPlayer16UpdateCursorImplE16WindowCursorType

// CTSSLSocket::Close()
#define CTSSLSocket_Close _ZN11CTSSLSocket5CloseEv
// CTSSLSocket::Connect(const char*, int, bool)
#define CTSSLSocket_Connect _ZN11CTSSLSocket7ConnectEPKcib
// CTSSLSocket::ConnectSSL(const char*, int, bool)
#define CTSSLSocket_ConnectSSL _ZN11CTSSLSocket10ConnectSSLEPKcib
// CTSSLSocket::Receive(char*, int)
#define CTSSLSocket_Receive _ZN11CTSSLSocket7ReceiveEPci
// CTSSLSocket::Send(const char*, int)
#define CTSSLSocket_Send _ZN11CTSSLSocket4SendEPKci

// CTViewClient::ClientRect(SRECT*)
#define CTViewClient_ClientRect _ZN12CTViewClient10ClientRectEP5SRECT
// CTViewClient::PlatformAllowsScrollWithTextSelection()
#define CTViewClient_PlatformAllowsScrollWithTextSelection _ZN12CTViewClient37PlatformAllowsScrollWithTextSelectionEv
// CTViewClient::PlatformHasHandlerForPasswordField()
#define CTViewClient_PlatformHasHandlerForPasswordField _ZN12CTViewClient34PlatformHasHandlerForPasswordFieldEv

// DataURLStream::StreamClose()
#define DataURLStream_StreamClose _ZN7avmplus13DataURLStream11StreamCloseEv

// DecompressorList::Select(int, bool)
#define DecompressorList_Select _ZN16DecompressorList6SelectEib

// DisplayList::AddStageVideoSWFallbacks()
#define DisplayList_AddStageVideoSWFallbacks _ZN11DisplayList24AddStageVideoSWFallbacksEv
// DisplayList::CreateRoot()
#define DisplayList_CreateRoot _ZN11DisplayList10CreateRootEv
// DisplayList::GetScreenUpdateRects(SRECT*)
#define DisplayList_GetScreenUpdateRects _ZN11DisplayList20GetScreenUpdateRectsEP5SRECT
// DisplayList::UpdateRects(SRECT const*, unsigned int)
#define DisplayList_UpdateRects _ZN11DisplayList11UpdateRectsEPK5SRECTj
// DisplayList::HitButton(SPOINT*, bool)
#define DisplayList_HitButton _ZN11DisplayList9HitButtonEP6SPOINTb
// DisplayList::HitTest(SPOINT*)
#define DisplayList_HitTest _ZN11DisplayList7HitTestEP6SPOINT
// DisplayList::Home()
#define DisplayList_Home _ZN11DisplayList4HomeEv
// DisplayList::Invalidate()
#define DisplayList_Invalidate _ZN11DisplayList10InvalidateEv
// DisplayList::InvalidateRect(SRECT const*)
#define DisplayList_InvalidateRect _ZN11DisplayList14InvalidateRectEPK5SRECT
// DisplayList::Pan(long, long, int)
#define DisplayList_Pan _ZN11DisplayList3PanElli
// DisplayList::SetBackgroundColor(SRGB, int)
#define DisplayList_SetBackgroundColor _ZN11DisplayList18SetBackgroundColorE4SRGBi
// DisplayList::SetCamera(int)
#define DisplayList_SetCamera _ZN11DisplayList9SetCameraEi
// DisplayList::setTransparentBackground(bool)
#define DisplayList_setTransparentBackground _ZN11DisplayList24setTransparentBackgroundEb
// DisplayList::SetZoomRect(long, long, long, long)
#define DisplayList_SetZoomRect _ZN11DisplayList11SetZoomRectEllll
// DisplayList::Zoom(int)
#define DisplayList_Zoom _ZN11DisplayList4ZoomEi

// ExceptionFrame::beginCatch()
#define ExceptionFrame_beginCatch _ZN7avmplus14ExceptionFrame10beginCatchEv
// ExceptionFrame::beginTry(AvmCore*)
#define ExceptionFrame_beginTry _ZN7avmplus14ExceptionFrame8beginTryEPNS_7AvmCoreE
// ExceptionFrame::endTry()
#define ExceptionFrame_endTry _ZN7avmplus14ExceptionFrame6endTryEv
// FillRect(Canvas*, SRECT const&, int)
#define FillRect _Z8FillRectP6CanvasRK5SRECTi
// EDevice::FillRect(int, int, int, int, SRGB)
#define EDevice_FillRect _ZN7EDevice8FillRectEiiii4SRGB
// EDevice::TextOut(float, float, EChar*, EChar*, int, SRGB, saffron::SSaffronRenderer*, RColor*)
#define EDevice_TextOut _ZN7EDevice7TextOutEffP5ECharS1_i4SRGBPN7saffron16SSaffronRendererEP6RColor

// EnterSecurityContext::EnterSecurityContext(CorePlayer*, SecurityContext ref)
#define EnterSecurityContext_construct _ZN20EnterSecurityContextC1EP10CorePlayerN4MMgc5GCAPI5GCRefI15SecurityContextEE
// EnterSecurityContext::EnterSecurityContext(CorePlayer*, ScriptObject ref)
#define EnterSecurityContext_constructFor _ZN20EnterSecurityContextC1EP10CorePlayerN4MMgc5GCAPI5GCRefI12ScriptObjectEE
// EnterSecurityContext::~EnterSecurityContext()
#define EnterSecurityContext_destroy _ZN20EnterSecurityContextD1Ev

// EventDispatcherObject::DispatchMenuEvent(String*, bool, bool, InteractiveObject ref, DisplayObject ref)
#define EventDispatcherObject_DispatchMenuEvent _ZN7avmplus21EventDispatcherObject17DispatchMenuEventEPNS_6StringEbbN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEENS5_INS_13DisplayObjectEEE
// EventDispatcherObject::DispatchMouseEvent(String*, bool, bool, double, double, InteractiveObject ref, int, int,
// bool*, bool)
#define EventDispatcherObject_DispatchMouseEvent _ZN7avmplus21EventDispatcherObject18DispatchMouseEventEPNS_6StringEbbddN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEEiiPbb
// EventDispatcherObject::DispatchStatusEvent(String*, bool, bool, String*, String*)
#define EventDispatcherObject_DispatchStatusEvent _ZN7avmplus21EventDispatcherObject19DispatchStatusEventEPNS_6StringEbbS2_S2_
// EventDispatcherObject::HasAnyEventListeners(String*, bool)
#define EventDispatcherObject_HasAnyEventListeners _ZN7avmplus21EventDispatcherObject20HasAnyEventListenersEPNS_6StringEb

// ExternalInterface::available(CorePlayer*)
#define ExternalInterface_available _ZN17ExternalInterface9availableEP10CorePlayer
// ExternalInterface::get__objectID(CorePlayer*, bool)
#define ExternalInterface_get__objectID _ZN17ExternalInterface13get__objectIDEP10CorePlayerb

// FileReference::RunLocalLoadThreadBody(void*)
#define FileReference_RunLocalLoadThreadBody _ZN13FileReference22RunLocalLoadThreadBodyEPv
// FileReference::RunLocalSaveThreadBody(void*)
#define FileReference_RunLocalSaveThreadBody _ZN13FileReference22RunLocalSaveThreadBodyEPv

// FileReferenceManager::Download(FileReference*, const char*, CorePlayer*, FlashString const&)
#define FileReferenceManager_Download _ZN20FileReferenceManager8DownloadEP13FileReferencePKcP10CorePlayerRK11FlashString

// FileStream::FileThreadFunc(void*)
#define FileStream_FileThreadFunc _ZN10FileStream14FileThreadFuncEPv

// MMgc::FixedMalloc::instances
#define FixedMalloc_instances _ZN4MMgc11FixedMalloc9instancesE
// MMgc::FixedMalloc::OutOfLineAlloc(unsigned long, MMgc::FixedMallocOpts)
#define FixedMalloc_OutOfLineAlloc _ZN4MMgc11FixedMalloc14OutOfLineAllocEmNS_15FixedMallocOptsE

// FlashFileString::FlashFileString()
#define FlashFileString_construct _ZN15FlashFileStringC1Ev
// FlashFileString::FlashFileString(E_UTF8, const char*)
#define FlashFileString_constructUtf8 _ZN15FlashFileStringC1E6E_UTF8PKc

// FlashString16::FlashString16(CorePlayer*, const char*, int)
#define FlashString16_construct _ZN13FlashString16C1EP10CorePlayerPKci

// FlashString::operator=(const char*)
#define FlashString_assign _ZN11FlashStringaSEPKc
// FlashString::Clear()
#define FlashString_Clear _ZN11FlashString5ClearEv
// FlashString::Set(const char*, int)
#define FlashString_Set _ZN11FlashString3SetEPKci

// FPADClient::broadcast(unsigned short, const char*, unsigned short, int)
#define FPADClient_broadcast _ZN10FPADClient9broadcastEtPKcti
// FPADClient::getProxyInfo()
#define FPADClient_getProxyInfo _ZN10FPADClient12getProxyInfoEv

// MMgc::GC::AllocRCRoot(unsigned long)
#define GC_AllocRCRoot _ZN4MMgc2GC11AllocRCRootEm
// MMgc::GC::GetActiveGC()
#define GC_GetActiveGC _ZN4MMgc2GC11GetActiveGCEv
// MMgc::GC::WriteBarrier(const void*, const void*)
#define GC_WriteBarrier _ZN4MMgc2GC12WriteBarrierEPKvS2_
// MMgc::GC::WriteBarrierRC(const void*, const void*)
#define GC_WriteBarrierRC _ZN4MMgc2GC14WriteBarrierRCEPKvS2_

// MMgc::GCAlloc::SweepGuts(MMgc::GCAlloc::GCBlock*)
#define GCAlloc_SweepGuts _ZN4MMgc7GCAlloc9SweepGutsEPNS0_7GCBlockE

// MMgc::GCHeap::Partition::ExpandHeapInternal(unsigned long, MMgc::GCHeap::HeapExpandStatus*)
#define GCHeap_Partition_ExpandHeapInternal _ZN4MMgc6GCHeap9Partition18ExpandHeapInternalEmPNS0_16HeapExpandStatusE

// MMgc::GCRoot::GCRoot(MMgc::GC*, const void*, unsigned long)
#define GCRoot_construct _ZN4MMgc6GCRootC1EPNS_2GCEPKvm

// MMgc::GCWeakRef::get()
#define GCWeakRef_get _ZN4MMgc9GCWeakRef3getEv

// vtable for H264VideoStreamSettingsObject
#define H264VideoStreamSettingsObject_vtable _ZTVN7avmplus29H264VideoStreamSettingsObjectE

// InteractiveObject::_setContextMenuOwner()
#define InteractiveObject__setContextMenuOwner _ZN7avmplus17InteractiveObject20_setContextMenuOwnerEv

// Isolate::newIsolate(int, int, Aggregate*)
#define Isolate_newIsolate _ZN7avmplus7Isolate10newIsolateEiiPNS_9AggregateE

// KeyboardClass::get_hasVirtualKeyboard()
#define KeyboardClass_get_hasVirtualKeyboard _ZN7avmplus13KeyboardClass22get_hasVirtualKeyboardEv
// KeyboardClass::get_physicalKeyboardType()
#define KeyboardClass_get_physicalKeyboardType _ZN7avmplus13KeyboardClass24get_physicalKeyboardTypeEv

// LoaderInfoObject::get_loaderURL()
#define LoaderInfoObject_get_loaderURL _ZN7avmplus16LoaderInfoObject13get_loaderURLEv
// LoaderInfoObject::get_url()
#define LoaderInfoObject_get_url _ZN7avmplus16LoaderInfoObject7get_urlEv

// LocalConnectionObject::allowDomain(int*, int)
#define LocalConnectionObject_allowDomain _ZN7avmplus21LocalConnectionObject11allowDomainEPii
// LocalConnectionObject::allowInsecureDomain(int*, int)
#define LocalConnectionObject_allowInsecureDomain _ZN7avmplus21LocalConnectionObject19allowInsecureDomainEPii
// LocalConnectionObject::close()
#define LocalConnectionObject_close _ZN7avmplus21LocalConnectionObject5closeEv
// LocalConnectionObject::connect(String*)
#define LocalConnectionObject_connect _ZN7avmplus21LocalConnectionObject7connectEPNS_6StringE
// LocalConnectionObject::get_client() const
#define LocalConnectionObject_get_client _ZNK7avmplus21LocalConnectionObject10get_clientEv
// LocalConnectionObject::get_domain()
#define LocalConnectionObject_get_domain _ZN7avmplus21LocalConnectionObject10get_domainEv
// LocalConnectionObject::get_isPerUser() const
#define LocalConnectionObject_get_isPerUser _ZNK7avmplus21LocalConnectionObject13get_isPerUserEv
// LocalConnectionObject::send(String*, String*, int*, int)
#define LocalConnectionObject_send _ZN7avmplus21LocalConnectionObject4sendEPNS_6StringES2_Pii
// LocalConnectionObject::set_client(int)
#define LocalConnectionObject_set_client _ZN7avmplus21LocalConnectionObject10set_clientEi
// LocalConnectionObject::set_isPerUser(bool)
#define LocalConnectionObject_set_isPerUser _ZN7avmplus21LocalConnectionObject13set_isPerUserEb

// Microphone::RunThreadBody(void*)
#define Microphone_RunThreadBody _ZN10Microphone13RunThreadBodyEPv

// MicrophoneInstanceManager::DefaultChanged()
#define MicrophoneInstanceManager_DefaultChanged _ZN25MicrophoneInstanceManager14DefaultChangedEv
// MicrophoneInstanceManager::GetMicrophone(ScriptAtom&)
#define MicrophoneInstanceManager_GetMicrophone _ZN25MicrophoneInstanceManager13GetMicrophoneER10ScriptAtom
// MicrophoneInstanceManager::PrivacyChanged()
#define MicrophoneInstanceManager_PrivacyChanged _ZN25MicrophoneInstanceManager14PrivacyChangedEv
// MicrophoneInstanceManager::SettingChanged()
#define MicrophoneInstanceManager_SettingChanged _ZN25MicrophoneInstanceManager14SettingChangedEv

// MicrophoneProvider::Create(Microphone*)
#define MicrophoneProvider_Create _ZN18MicrophoneProvider6CreateEP10Microphone
// MicrophoneProvider::CreateEnhanced(Microphone*)
#define MicrophoneProvider_CreateEnhanced _ZN18MicrophoneProvider14CreateEnhancedEP10Microphone

// MouseClass::get_cursor()
#define MouseClass_get_cursor _ZN7avmplus10MouseClass10get_cursorEv

// MouseDesktop::GetSupportsNativeCursorImpl()
#define MouseDesktop_GetSupportsNativeCursorImpl _ZN10coreplayer12MouseDesktop27GetSupportsNativeCursorImplEv
// MouseDesktop::RegisterCursorImpl(String*, MouseCursorDataObject*)
#define MouseDesktop_RegisterCursorImpl _ZN10coreplayer12MouseDesktop18RegisterCursorImplEPN7avmplus6StringEPNS1_21MouseCursorDataObjectE
// MouseDesktop::SetCursorImpl(String*)
#define MouseDesktop_SetCursorImpl _ZN10coreplayer12MouseDesktop13SetCursorImplEPN7avmplus6StringE
// MouseDesktop::UnregisterCursorImpl(String*)
#define MouseDesktop_UnregisterCursorImpl _ZN10coreplayer12MouseDesktop20UnregisterCursorImplEPN7avmplus6StringE

// mpi_debugstr(const char*)
#define mpi_debugstr _Z12mpi_debugstrPKc

// MultitouchClass::get_inputMode()
#define MultitouchClass_get_inputMode _ZN7avmplus15MultitouchClass13get_inputModeEv
// MultitouchClass::get_supportedGestures()
#define MultitouchClass_get_supportedGestures _ZN7avmplus15MultitouchClass21get_supportedGesturesEv

// MutexClass::getMutexSupported(Toplevel ref)
#define MutexClass_getMutexSupported _ZN7avmplus10MutexClass17getMutexSupportedEN4MMgc5GCAPI5GCRefINS_8ToplevelEEE

// NativeInitializer::fillInMethods(NativeMethodInfo const*)
#define NativeInitializer_fillInMethods _ZN7avmplus17NativeInitializer13fillInMethodsEPKNS_16NativeMethodInfoE

// NativeStage::DispatchProc(NativeInfo*)
#define NativeStage_DispatchProc _ZN11NativeStageL12DispatchProcEP10NativeInfo

// NativeTextField::DispatchProc(NativeInfo*)
#define NativeTextField_DispatchProc _ZN15NativeTextField12DispatchProcEP10NativeInfo

// NetConnectionIO::RunReadThreadBody(void*)
#define NetConnectionIO_RunReadThreadBody _ZN15NetConnectionIO17RunReadThreadBodyEPv
// NetConnectionIO::RunWriteThreadBody(void*)
#define NetConnectionIO_RunWriteThreadBody _ZN15NetConnectionIO18RunWriteThreadBodyEPv

// NetStream::DataFeedThreadEntryFunc(void*)
#define NetStream_DataFeedThreadEntryFunc _ZN9NetStream23DataFeedThreadEntryFuncEPv

// NetStreamObject::get_videoStreamSettings()
#define NetStreamObject_get_videoStreamSettings _ZN7avmplus15NetStreamObject23get_videoStreamSettingsEv
// NetStreamObject::set_videoStreamSettings(VideoStreamSettingsObject*)
#define NetStreamObject_set_videoStreamSettings _ZN7avmplus15NetStreamObject23set_videoStreamSettingsEPNS_25VideoStreamSettingsObjectE

// NetworkASync::PlatformNotifyPlayerRunLoop(CorePlayer*)
#define NetworkASync_PlatformNotifyPlayerRunLoop _ZN12NetworkASync27PlatformNotifyPlayerRunLoopEP10CorePlayer

// OpenGLES2DisplayContext::GetStage3DPlane(int)
#define OpenGLES2DisplayContext_GetStage3DPlane _ZN23OpenGLES2DisplayContext15GetStage3DPlaneEi
// OpenGLES2DisplayContext::InvalidatePlanes()
#define OpenGLES2DisplayContext_InvalidatePlanes _ZN23OpenGLES2DisplayContext16InvalidatePlanesEv
// OpenGLES2DisplayContext::NeedsPlaneRender() const
#define OpenGLES2DisplayContext_NeedsPlaneRender _ZNK23OpenGLES2DisplayContext16NeedsPlaneRenderEv
// OpenGLES2DisplayContext::RenderPlanes()
#define OpenGLES2DisplayContext_RenderPlanes _ZN23OpenGLES2DisplayContext12RenderPlanesEv
// OpenGLES2DisplayContext::SetPlane(IVideoPlane*, int)
#define OpenGLES2DisplayContext_SetPlane _ZN23OpenGLES2DisplayContext8SetPlaneEP11IVideoPlanei
// OpenGLES2DisplayContext::SetStage3DPlane(HWVideoPlane*, int)
#define OpenGLES2DisplayContext_SetStage3DPlane _ZN23OpenGLES2DisplayContext15SetStage3DPlaneEP12HWVideoPlanei

// operator delete(void*)
#define operator_delete _ZdlPv
// operator delete[](void*)
#define operator_deleteArray _ZdaPv
// operator new(unsigned long)
#define operator_new _Znwm
// operator new(unsigned long, std::nothrow_t const&)
#define operator_new_nothrow _ZnwmRKSt9nothrow_t
// operator new[](unsigned long)
#define operator_newArray _Znam
// operator new[](unsigned long, std::nothrow_t const&)
#define operator_newArray_nothrow _ZnamRKSt9nothrow_t

// OsXLocalConnectionManager::LcdLock()
#define OsXLocalConnectionManager_LcdLock _ZN25OsXLocalConnectionManager7LcdLockEv
// OsXLocalConnectionManager::LcdUnlock()
#define OsXLocalConnectionManager_LcdUnlock _ZN25OsXLocalConnectionManager9LcdUnlockEv

// PerformColorTransformThread(Canvas*, SRECT const&, ColorTransform const&)
#define PerformColorTransformThread _Z27PerformColorTransformThreadP6CanvasRK5SRECTRK14ColorTransform

// PixelBlit32Ato32_C(BlitContext const&)
#define PixelBlit32Ato32_C _ZL18PixelBlit32Ato32_CRK11BlitContext

// PixelBlitThread(BitmapHelper*, Canvas*, SRECT const&, SRECT&, Canvas*, SRECT const&, bool, bool)
#define PixelBlitThread _Z15PixelBlitThreadP12BitmapHelperP6CanvasRK5SRECTRS3_S2_S5_bb

// PlatformCamera::AddMode(int, int, int)
#define PlatformCamera_AddMode _ZN14PlatformCamera7AddModeEiii
// PlatformCamera::PlatformCamera(CoreGlobals*, CoreCamera*, PlatformCameraInternal*)
#define PlatformCamera_construct _ZN14PlatformCameraC1EP11CoreGlobalsP10CoreCameraP22PlatformCameraInternal
// PlatformCamera::get_isSupported()
#define PlatformCamera_get_isSupported _ZN14PlatformCamera15get_isSupportedEv
// PlatformCamera::GetName(CorePlayer*, ScriptAtom*)
#define PlatformCamera_GetName _ZN14PlatformCamera7GetNameEP10CorePlayerP10ScriptAtom
// PlatformCamera::InitializeModes(CameraMode*)
#define PlatformCamera_InitializeModes _ZN14PlatformCamera15InitializeModesEP10CameraMode
// PlatformCamera::PauseCapture()
#define PlatformCamera_PauseCapture _ZN14PlatformCamera12PauseCaptureEv
// PlatformCamera::PullFrame(char*)
#define PlatformCamera_PullFrame _ZN14PlatformCamera9PullFrameEPc
// PlatformCamera::StartCapture()
#define PlatformCamera_StartCapture _ZN14PlatformCamera12StartCaptureEv
// PlatformCamera::StopCapture(bool)
#define PlatformCamera_StopCapture _ZN14PlatformCamera11StopCaptureEb

// PlatformCameraManager::LazyInitialize(const char*)
#define PlatformCameraManager_LazyInitialize _ZN21PlatformCameraManager14LazyInitializeEPKc

// PlatformEClipboard::CanPaste()
#define PlatformEClipboard_CanPaste _ZN18PlatformEClipboard8CanPasteEv
// PlatformEClipboard::GetClipboard(int)
#define PlatformEClipboard_GetClipboard _ZN18PlatformEClipboard12GetClipboardEi
// PlatformEClipboard::SetClipboard(const char*, int)
#define PlatformEClipboard_SetClipboard _ZN18PlatformEClipboard12SetClipboardEPKci
// PlatformEClipboard::SetRichTextClipboard(const char*, const char*)
#define PlatformEClipboard_SetRichTextClipboard _ZN18PlatformEClipboard20SetRichTextClipboardEPKcS1_

// PlatformFileReferenceManager::Download(FileReference*, const char*, CorePlayer*, FlashString const&)
#define PlatformFileReferenceManager_Download _ZN28PlatformFileReferenceManager8DownloadEP13FileReferencePKcP10CorePlayerRK11FlashString

// PlatformMp3Decoder::PlatformMp3Decoder()
#define PlatformMp3Decoder_construct _ZN18PlatformMp3DecoderC1Ev
// PlatformMp3Decoder::Decode(unsigned char*, int, int*, int*, int*)
#define PlatformMp3Decoder_Decode _ZN18PlatformMp3Decoder6DecodeEPhiPiS1_S1_
// PlatformMp3Decoder::~PlatformMp3Decoder()
#define PlatformMp3Decoder_destroy _ZN18PlatformMp3DecoderD1Ev
// PlatformMp3Decoder::Finish()
#define PlatformMp3Decoder_Finish _ZN18PlatformMp3Decoder6FinishEv
// PlatformMp3Decoder::Init()
#define PlatformMp3Decoder_Init _ZN18PlatformMp3Decoder4InitEv
// PlatformMp3Decoder::IsSrcBufferInUse(unsigned const char*, unsigned int)
#define PlatformMp3Decoder_IsSrcBufferInUse _ZN18PlatformMp3Decoder16IsSrcBufferInUseEPKhj
// PlatformMp3Decoder::Refill(int, unsigned char*)
#define PlatformMp3Decoder_Refill _ZN18PlatformMp3Decoder6RefillEiPh
// PlatformMp3Decoder::SourceBufferReallocated(unsigned const char*, int, unsigned char*)
#define PlatformMp3Decoder_SourceBufferReallocated _ZN18PlatformMp3Decoder23SourceBufferReallocatedEPKhiPh

// PlatformSecureSocket::InitiateSSL(const char*)
#define PlatformSecureSocket_InitiateSSL _ZN20PlatformSecureSocket11InitiateSSLEPKc
// PlatformSecureSocket::Supported()
#define PlatformSecureSocket_Supported _ZN20PlatformSecureSocket9SupportedEv
// PlatformSecureSocket::ThreadMain(void*)
#define PlatformSecureSocket_ThreadMain _ZN20PlatformSecureSocket10ThreadMainEPv

// PlatformSocket::ThreadMain(void*)
#define PlatformSocket_ThreadMain _ZN14PlatformSocket10ThreadMainEPv

// PlayerAvmCore::constant(StringConstants::StringConstant) const
#define PlayerAvmCore_constant _ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE
// PlayerAvmCore::getDefaultAPI()
#define PlayerAvmCore_getDefaultAPI _ZN7avmplus13PlayerAvmCore13getDefaultAPIEv
// PlayerAvmCore::StartTimeout()
#define PlayerAvmCore_StartTimeout _ZN7avmplus13PlayerAvmCore12StartTimeoutEv

// PlayerDebugger::OnRewind()
#define PlayerDebugger_OnRewind _ZN14PlayerDebugger8OnRewindEv
// PlayerDebugger::OnToggleLoop()
#define PlayerDebugger_OnToggleLoop _ZN14PlayerDebugger12OnToggleLoopEv
// PlayerDebugger::OnTogglePlay()
#define PlayerDebugger_OnTogglePlay _ZN14PlayerDebugger12OnTogglePlayEv
// PlayerDebugger::OnZoom100()
#define PlayerDebugger_OnZoom100 _ZN14PlayerDebugger9OnZoom100Ev
// PlayerDebugger::OnZoomIn()
#define PlayerDebugger_OnZoomIn _ZN14PlayerDebugger8OnZoomInEv
// PlayerDebugger::OnZoomOut()
#define PlayerDebugger_OnZoomOut _ZN14PlayerDebugger9OnZoomOutEv

// PlayerScriptObject::splayer() const
#define PlayerScriptObject_splayer _ZNK7avmplus18PlayerScriptObject7splayerEv
// PlayerScriptObject::toplevel() const
#define PlayerScriptObject_toplevel _ZNK7avmplus18PlayerScriptObject8toplevelEv

// PlayerToplevel::checkNull(void*, const char*)
#define PlayerToplevel_checkNull _ZN7avmplus14PlayerToplevel9checkNullEPvPKc
// PlayerToplevel::enumToString(EnumString*, const char*, int)
#define PlayerToplevel_enumToString _ZN7avmplus14PlayerToplevel12enumToStringEPNS_10EnumStringEPKci
// PlayerToplevel::stringToEnum(EnumString*, const char*, String*)
#define PlayerToplevel_stringToEnum _ZN7avmplus14PlayerToplevel12stringToEnumEPNS_10EnumStringEPKcPNS_6StringE

// DisplayList::SetCursorBlink(bool)
#define DisplayList_SetCursorBlink _ZN11DisplayList14SetCursorBlinkEb
// RichEdit::CalcXPos(int, int, int*, bool, int*)
#define RichEdit_CalcXPos _ZN8RichEdit8CalcXPosEiiPibS0_
// RichEdit::GetCursorColor(int, int)
#define RichEdit_GetCursorColor _ZN8RichEdit14GetCursorColorEii
// RichEdit::HandleKeyPress(FlashKey const&)
#define RichEdit_HandleKeyPress _ZN8RichEdit14HandleKeyPressERK8FlashKey
// RichEdit::IndexToRowCol(int, int&, int&) const
#define RichEdit_IndexToRowCol _ZNK8RichEdit13IndexToRowColEiRiS0_
// RichEdit::IsReadOnly()
#define RichEdit_IsReadOnly _ZN8RichEdit10IsReadOnlyEv
// RichEdit::OnFocus(bool)
#define RichEdit_OnFocus _ZN8RichEdit7OnFocusEb
// RichEdit::handleMouseDown(MouseEvent&)
#define RichEdit_handleMouseDown _ZN8RichEdit15handleMouseDownER10MouseEvent
// RichEdit::SetVScrollIndex(int)
#define RichEdit_SetVScrollIndex _ZN8RichEdit15SetVScrollIndexEi

// RRun::CalcColor(int, int, RGBI*) const
#define RRun_CalcColor _ZNK4RRun9CalcColorEiiP4RGBI

// RRunAllocator::AllocBlock()
#define RRunAllocator_AllocBlock _ZN13RRunAllocator10AllocBlockEv

// runtime::AIRRuntime::getRuntime()
#define runtime_AIRRuntime_getRuntime _ZN7runtime10AIRRuntime10getRuntimeEv

// SampleClass::gcTrace(MMgc::GC*, unsigned long)
#define SampleClass_gcTrace _ZN7avmplus11SampleClass7gcTraceEPN4MMgc2GCEm
// vtable for SampleClass
#define SampleClass_vtable _ZTVN7avmplus11SampleClassE

// SampleObject::gcTrace(MMgc::GC*, unsigned long)
#define SampleObject_gcTrace _ZN7avmplus12SampleObject7gcTraceEPN4MMgc2GCEm
// vtable for SampleObject
#define SampleObject_vtable _ZTVN7avmplus12SampleObjectE

// vtable for SaveDialogResult
#define SaveDialogResult_vtable _ZTV16SaveDialogResult

// SBitmapCore::GetBMColorTable()
#define SBitmapCore_GetBMColorTable _ZN11SBitmapCore15GetBMColorTableEv
// SBitmapCore::GetBMBaseAddr()
#define SBitmapCore_GetBMBaseAddr _ZN11SBitmapCore13GetBMBaseAddrEv
// SBitmapCore::LockBits(bool)
#define SBitmapCore_LockBits _ZN11SBitmapCore8LockBitsEb
// SBitmapCore::PICreate(EBitmapType, int, int, SColorTable*, bool, bool)
#define SBitmapCore_PICreate _ZN11SBitmapCore8PICreateE11EBitmapTypeiiP11SColorTablebb
// SBitmapCore::Restore()
#define SBitmapCore_Restore _ZN11SBitmapCore7RestoreEv
// SBitmapCore::UnlockBits()
#define SBitmapCore_UnlockBits _ZN11SBitmapCore10UnlockBitsEv

// ScriptAtom::ScriptAtom()
#define ScriptAtom_construct _ZN10ScriptAtomC1Ev
// ScriptAtom::~ScriptAtom()
#define ScriptAtom_destroy _ZN10ScriptAtomD1Ev
// ScriptAtom::GetScriptObject() const
#define ScriptAtom_GetScriptObject _ZNK10ScriptAtom15GetScriptObjectEv
// ScriptAtom::GetType() const
#define ScriptAtom_GetType _ZNK10ScriptAtom7GetTypeEv
// ScriptAtom::NewArray(CorePlayer*)
#define ScriptAtom_NewArray _ZN10ScriptAtom8NewArrayEP10CorePlayer
// ScriptAtom::NewObject(CorePlayer*)
#define ScriptAtom_NewObject _ZN10ScriptAtom9NewObjectEP10CorePlayer
// ScriptAtom::SetBoolean(bool)
#define ScriptAtom_SetBoolean _ZN10ScriptAtom10SetBooleanEb
// ScriptAtom::SetMovieClip(ScriptThread ref)
#define ScriptAtom_SetMovieClip _ZN10ScriptAtom12SetMovieClipEN4MMgc5GCAPI5GCRefI12ScriptThreadEE
// ScriptAtom::SetNumber(double, CorePlayer*)
#define ScriptAtom_SetNumber _ZN10ScriptAtom9SetNumberEdP10CorePlayer
// ScriptAtom::SetScriptObject(ScriptObject ref)
#define ScriptAtom_SetScriptObject _ZN10ScriptAtom15SetScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE
// ScriptAtom::SetString(CorePlayer*, const char*, int)
#define ScriptAtom_SetString _ZN10ScriptAtom9SetStringEP10CorePlayerPKci

// ScriptObject::GetAt(int, ScriptAtom&)
#define ScriptObject_GetAt _ZN12ScriptObject5GetAtEiR10ScriptAtom
// ScriptObject::GetLength()
#define ScriptObject_GetLength _ZN12ScriptObject9GetLengthEv
// ScriptObject::Push(ScriptAtom const&, unsigned short)
#define ScriptObject_Push _ZN12ScriptObject4PushERK10ScriptAtomt
// ScriptObject::SetDestroyFunc(void (*)(ScriptObject ref, unsigned long))
#define ScriptObject_SetDestroyFunc _ZN12ScriptObject14SetDestroyFuncEPFvN4MMgc5GCAPI5GCRefIS_EEmE
// ScriptObject::SetupNativeProperties(const char*, void (*)(NativeInfo*), unsigned int)
#define ScriptObject_SetupNativeProperties _ZN12ScriptObject21SetupNativePropertiesEPKcPFvP10NativeInfoEj
// ScriptObject::SetUserData(unsigned long)
#define ScriptObject_SetUserData _ZN12ScriptObject11SetUserDataEm
// ScriptObject::SetVariable(const char*, const char*)
#define ScriptObject_SetVariable _ZN12ScriptObject11SetVariableEPKcS1_

// ScriptPlayer::PushDataBuf(unsigned const char*, int, bool*, bool)
#define ScriptPlayer_PushDataBuf _ZN12ScriptPlayer11PushDataBufEPKhiPbb
// ScriptPlayer::PushDataComplete()
#define ScriptPlayer_PushDataComplete _ZN12ScriptPlayer16PushDataCompleteEv

// ScriptThread::FindFrameLabel(int)
#define ScriptThread_FindFrameLabel _ZN12ScriptThread14FindFrameLabelEi
// ScriptThread::FindLabel(const char*, int, bool)
#define ScriptThread_FindLabel _ZN12ScriptThread9FindLabelEPKcib
// ScriptThread::Play(bool)
#define ScriptThread_Play _ZN12ScriptThread4PlayEb
// ScriptThread::Seek(int)
#define ScriptThread_Seek _ZN12ScriptThread4SeekEi
// ScriptThread::StopPlay()
#define ScriptThread_StopPlay _ZN12ScriptThread8StopPlayEv

// SecurityClass::showSettings(String*)
#define SecurityClass_showSettings _ZN7avmplus13SecurityClass12showSettingsEPNS_6StringE

// SecurityContext::CanAccess(SecurityContext ref, bool)
#define SecurityContext_CanAccess _ZN15SecurityContext9CanAccessEN4MMgc5GCAPI5GCRefIS_EEb
// SecurityContext::GetIdentifyingUrl()
#define SecurityContext_GetIdentifyingUrl _ZN15SecurityContext17GetIdentifyingUrlEv
// SecurityContext::GetSettingsExact()
#define SecurityContext_GetSettingsExact _ZN15SecurityContext16GetSettingsExactEv
// SecurityContext::SetSettingsExact(bool)
#define SecurityContext_SetSettingsExact _ZN15SecurityContext16SetSettingsExactEb

// SecurityContextTable::GetContextForURLCore(UrlResolution&, int, bool, bool, SecurityLocalOption, ScriptPlayer ref,
// bool, DisplayList ref, bool)
#define SecurityContextTable_GetContextForURLCore _ZN20SecurityContextTable20GetContextForURLCoreER13UrlResolutionibb19SecurityLocalOptionN4MMgc5GCAPI5GCRefI12ScriptPlayerEEbNS5_I11DisplayListEEb

// SettingsAccess::EnsurePlayerSettings()
#define SettingsAccess_EnsurePlayerSettings _ZN14SettingsAccess20EnsurePlayerSettingsEv
// SettingsAccess::GetSetting(SecurityContext ref, const char*)
#define SettingsAccess_GetSetting _ZN14SettingsAccess10GetSettingEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc

// SettingsManager::DispatchProc(NativeInfo*)
#define SettingsManager_DispatchProc _ZN15SettingsManager12DispatchProcEP10NativeInfo
// SettingsManager::DoPrivacyStatus(ScriptObject ref, const char*)
#define SettingsManager_DoPrivacyStatus _ZN15SettingsManager15DoPrivacyStatusEN4MMgc5GCAPI5GCRefI12ScriptObjectEEPKc
// SettingsManager::GetDiskUsageLimit(SecurityContext ref)
#define SettingsManager_GetDiskUsageLimit _ZN15SettingsManager17GetDiskUsageLimitEN4MMgc5GCAPI5GCRefI15SecurityContextEE
// SettingsManager::GetPlayerBoolSetting(const char*)
#define SettingsManager_GetPlayerBoolSetting _ZN15SettingsManager20GetPlayerBoolSettingEPKc
// SettingsManager::GetPlayerIntSetting(const char*)
#define SettingsManager_GetPlayerIntSetting _ZN15SettingsManager19GetPlayerIntSettingEPKc
// SettingsManager::GetPlayerStringSetting(const char*, FlashString16&)
#define SettingsManager_GetPlayerStringSetting _ZN15SettingsManager22GetPlayerStringSettingEPKcR13FlashString16
// SettingsManager::IsMuted(ScriptObject ref, bool)
#define SettingsManager_IsMuted _ZN15SettingsManager7IsMutedEN4MMgc5GCAPI5GCRefI12ScriptObjectEEb
// SettingsManager::SetPlayerStringSetting(const char*, ScriptAtom*)
#define SettingsManager_SetPlayerStringSetting _ZN15SettingsManager22SetPlayerStringSettingEPKcP10ScriptAtom
// SettingsManager::ShowSettings(SettingsManager::EPanel)
#define SettingsManager_ShowSettings _ZN15SettingsManager12ShowSettingsENS_6EPanelE

// ShaderJobManager::ThreadFunc(void*)
#define ShaderJobManager_ThreadFunc _ZN7avmplus16ShaderJobManager10ThreadFuncEPv

// SharedObject::GetCurrentDomainDiskUsage(CorePlayer*, SecurityContext ref, const char*, EDiskUsageMedium)
#define SharedObject_GetCurrentDomainDiskUsage _ZN12SharedObject25GetCurrentDomainDiskUsageEP10CorePlayerN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc16EDiskUsageMedium
// SharedObject::UpdateClient(bool, double, bool)
#define SharedObject_UpdateClient _ZN12SharedObject12UpdateClientEbdb

// SharedObjectList::DiskUsageCallback(int, int)
#define SharedObjectList_DiskUsageCallback _ZN16SharedObjectList17DiskUsageCallbackEii
// SharedObjectList::PurgeDomainData(SecurityContext ref, const char*)
#define SharedObjectList_PurgeDomainData _ZN16SharedObjectList15PurgeDomainDataEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc

// ShowLocalSecurityDialog::ShowLocalSecurityDialog(CorePlayer*, bool)
#define ShowLocalSecurityDialog_construct _ZN23ShowLocalSecurityDialogC1EP10CorePlayerb
// ShowLocalSecurityDialog::~ShowLocalSecurityDialog()
#define ShowLocalSecurityDialog_destroy _ZN23ShowLocalSecurityDialogD1Ev

// ShowSandboxErrors::ShowSandboxErrors(CorePlayer*, bool)
#define ShowSandboxErrors_construct _ZN17ShowSandboxErrorsC1EP10CorePlayerb
// ShowSandboxErrors::~ShowSandboxErrors()
#define ShowSandboxErrors_destroy _ZN17ShowSandboxErrorsD1Ev

// SObject::CalcSObjectVersion()
#define SObject_CalcSObjectVersion _ZN7SObject18CalcSObjectVersionEv
// SObject::GetCorePlayer() const
#define SObject_GetCorePlayer _ZNK7SObject13GetCorePlayerEv
// SObject::GetDisplay() const
#define SObject_GetDisplay _ZNK7SObject10GetDisplayEv
// SObject::GetDisplayObject()
#define SObject_GetDisplayObject _ZN7SObject16GetDisplayObjectEv
// SObject::GetInteractiveObject()
#define SObject_GetInteractiveObject _ZN7SObject20GetInteractiveObjectEv
// SObject::GetOwnerThread()
#define SObject_GetOwnerThread _ZN7SObject14GetOwnerThreadEv
// SObject::Modify(int, bool*)
#define SObject_Modify _ZN7SObject6ModifyEiPb
// SObject::SetDisplayObject(DisplayObject ref)
#define SObject_SetDisplayObject _ZN7SObject16SetDisplayObjectEN4MMgc5GCAPI5GCRefIN7avmplus13DisplayObjectEEE

// vtable for FlashVideo::SorensonSWAdapter
#define SorensonSWAdapter_vtable _ZTVN10FlashVideo17SorensonSWAdapterE

// SorensonVideoCompressor::CreateVideoMessage(TVideoState*, int*)
#define SorensonVideoCompressor_CreateVideoMessage _ZN23SorensonVideoCompressor18CreateVideoMessageEP11TVideoStatePi

// SPOINT::Length() const
#define SPOINT_Length _ZNK6SPOINT6LengthEv

// Stage3DClass::createInstanceProc(ClassClosure*)
#define Stage3DClass_createInstanceProc _ZN7avmplus12Stage3DClass18createInstanceProcEPNS_12ClassClosureE

// Stage3DObject::DoDispatchPendingStage3DEvent(View ref)
#define Stage3DObject_DoDispatchPendingStage3DEvent _ZN7avmplus13Stage3DObject29DoDispatchPendingStage3DEventEN4MMgc5GCAPI5GCRefIN10coreplayer4ViewEEE
// Stage3DObject::GetTransformedViewPort(View ref) const
#define Stage3DObject_GetTransformedViewPort _ZNK7avmplus13Stage3DObject22GetTransformedViewPortEN4MMgc5GCAPI5GCRefIN10coreplayer4ViewEEE
// Stage3DObject::IsEnabled() const
#define Stage3DObject_IsEnabled _ZNK7avmplus13Stage3DObject9IsEnabledEv
// Stage3DObject::SetParentStage(StageObject ref, int)
#define Stage3DObject_SetParentStage _ZN7avmplus13Stage3DObject14SetParentStageEN4MMgc5GCAPI5GCRefINS_11StageObjectEEEi
// Stage3DObject::UpdatePlane()
#define Stage3DObject_UpdatePlane _ZN7avmplus13Stage3DObject11UpdatePlaneEv

// StageNative::GetStage3DsImpl(StageObject ref)
#define StageNative_GetStage3DsImpl _ZN10coreplayer11StageNative15GetStage3DsImplEN4MMgc5GCAPI5GCRefIN7avmplus11StageObjectEEE

// StageObject::get_colorCorrection()
#define StageObject_get_colorCorrection _ZN7avmplus11StageObject19get_colorCorrectionEv
// StageObject::RequireOwnerPermissions()
#define StageObject_RequireOwnerPermissions _ZN7avmplus11StageObject23RequireOwnerPermissionsEv
// StageObject::set_colorCorrection(String*)
#define StageObject_set_colorCorrection _ZN7avmplus11StageObject19set_colorCorrectionEPNS_6StringE

// std::__1::__vector_base_common<true>::__throw_length_error() const
#define std___1___vector_base_common___throw_length_error _ZNKSt3__120__vector_base_commonILb1EE20__throw_length_errorEv
// std::__1::__vector_base_common<true>::__throw_out_of_range() const
#define std___1___vector_base_common___throw_out_of_range _ZNKSt3__120__vector_base_commonILb1EE20__throw_out_of_rangeEv
// std::length_error::~length_error()
#define std_length_error_destroy _ZNSt12length_errorD1Ev
// std::logic_error::logic_error(const char*)
#define std_logic_error_constructBase _ZNSt11logic_errorC2EPKc
// std::nothrow
#define std_nothrow _ZSt7nothrow
// std::terminate()
#define std_terminate _ZSt9terminatev

// String::equalsLatin1(const char*, int) const
#define String_equalsLatin1 _ZNK7avmplus6String12equalsLatin1EPKci

// StUTF8String::StUTF8String(String*)
#define StUTF8String_construct _ZN7avmplus12StUTF8StringC1EPNS_6StringE
// StUTF8String::~StUTF8String()
#define StUTF8String_destroy _ZN7avmplus12StUTF8StringD1Ev

// FlashVideo::SyncVideoAdapterBase::SyncVideoAdapterBase(CTPlayer*)
#define SyncVideoAdapterBase_constructBase _ZN10FlashVideo20SyncVideoAdapterBaseC2EP8CTPlayer
// FlashVideo::SyncVideoAdapterBase::~SyncVideoAdapterBase()
#define SyncVideoAdapterBase_destroyBase _ZN10FlashVideo20SyncVideoAdapterBaseD2Ev
// FlashVideo::SyncVideoAdapterBase::NotifyEOF()
#define SyncVideoAdapterBase_NotifyEOF _ZN10FlashVideo20SyncVideoAdapterBase9NotifyEOFEv
// FlashVideo::SyncVideoAdapterBase::Seek(int)
#define SyncVideoAdapterBase_Seek _ZN10FlashVideo20SyncVideoAdapterBase4SeekEi

// SystemCapabilities::SetCapabilitiesString(CorePlayer*, FlashString*)
#define SystemCapabilities_SetCapabilitiesString _ZN18SystemCapabilities21SetCapabilitiesStringEP10CorePlayerP11FlashString

// TCMessage::TCMessage(unsigned int)
#define TCMessage_construct _ZN9TCMessageC1Ej
// TCMessage::setMsgLen(unsigned int)
#define TCMessage_setMsgLen _ZN9TCMessage9setMsgLenEj
// TCMessage::setMsgTime(unsigned int)
#define TCMessage_setMsgTime _ZN9TCMessage10setMsgTimeEj

// TextFieldObject::get_mouseWheelEnabled()
#define TextFieldObject_get_mouseWheelEnabled _ZN7avmplus15TextFieldObject21get_mouseWheelEnabledEv
// TextFieldObject::set_mouseWheelEnabled(bool)
#define TextFieldObject_set_mouseWheelEnabled _ZN7avmplus15TextFieldObject21set_mouseWheelEnabledEb

// ThreadList::Remove(TSafeThread*)
#define ThreadList_Remove _ZN10ThreadList6RemoveEP11TSafeThread

// Toplevel::throwIllegalOperationError(int)
#define Toplevel_throwIllegalOperationError _ZN7avmplus8Toplevel26throwIllegalOperationErrorEi

// TSafeThread::CheckForSuspend()
#define TSafeThread_CheckForSuspend _ZN11TSafeThread15CheckForSuspendEv
// TSafeThread::Start(void (*)(void*), void*, TSafeThread::EPriority, const char*, unsigned int, ThreadList*)
#define TSafeThread_Start _ZN11TSafeThread5StartEPFvPvES0_NS_9EPriorityEPKcjP10ThreadList
// TSafeThread::Stop(int)
#define TSafeThread_Stop _ZN11TSafeThread4StopEi

// TThreadWait::Kick()
#define TThreadWait_Kick _ZN11TThreadWait4KickEv
// TThreadWait::DoSleep(int)
#define TThreadWait_DoSleep _ZN11TThreadWait7DoSleepEi
// TThreadWait::DoYield()
#define TThreadWait_DoYield _ZN11TThreadWait7DoYieldEv
// TThreadWait::Wait(unsigned int)
#define TThreadWait_Wait _ZN11TThreadWait4WaitEj

// ListImpl<Unmanaged*, DataListHelper<Unmanaged*, 0ul> >::removeAt(unsigned int)
#define UnmanagedList_removeAt _ZN7avmplus8ListImplIPNS_9UnmanagedENS_14DataListHelperIS2_Lm0EEEE8removeAtEj

// URLRequest::URLRequest(CorePlayer*)
#define URLRequest_construct _ZN10URLRequestC1EP10CorePlayer

// UrlResolution::~UrlResolution()
#define UrlResolution_destroyBase _ZN13UrlResolutionD2Ev
// UrlResolution::Set(const char*, UrlResolution const*, bool)
#define UrlResolution_Set _ZN13UrlResolution3SetEPKcPKS_b

// URLStreamBuffer::Write(unsigned const char*, unsigned int)
#define URLStreamBuffer_Write _ZN7avmplus15URLStreamBuffer5WriteEPKhj

// VideoClassFactoryImpl::CreateAsyncDecoder(FlashVideo::VideoCodecs, FlashVideo::AudioCodecs)
#define VideoClassFactoryImpl_CreateAsyncDecoder _ZN21VideoClassFactoryImpl18CreateAsyncDecoderEN10FlashVideo11VideoCodecsENS0_11AudioCodecsE

// VideoCompressor::HaveMessage()
#define VideoCompressor_HaveMessage _ZN15VideoCompressor11HaveMessageEv

// VideoDecompressor::BlitBuffer(int, int)
#define VideoDecompressor_BlitBuffer _ZN17VideoDecompressor10BlitBufferEii
// VideoDecompressor::BlitNewLine(int, int, int)
#define VideoDecompressor_BlitNewLine _ZN17VideoDecompressor11BlitNewLineEiii
// VideoDecompressor::BlitTo32(long, long, int, unsigned int*)
#define VideoDecompressor_BlitTo32 _ZN17VideoDecompressor8BlitTo32ElliPj
// VideoDecompressor::BlitTo32Single(long, long, unsigned int*)
#define VideoDecompressor_BlitTo32Single _ZN17VideoDecompressor14BlitTo32SingleEllPj
// VideoDecompressor::CreateBGRA(SBitmapCore*)
#define VideoDecompressor_CreateBGRA _ZN17VideoDecompressor10CreateBGRAEP11SBitmapCore

// VideoObject::set_smoothing(bool)
#define VideoObject_set_smoothing _ZN7avmplus11VideoObject13set_smoothingEb

// View::GetFullScreen() const
#define View_GetFullScreen _ZNK10coreplayer4View13GetFullScreenEv
// View::CalculateCursor()
#define View_CalculateCursor _ZN10coreplayer4View15CalculateCursorEv
// View::CancelCapture(bool)
#define View_CancelCapture _ZN10coreplayer4View13CancelCaptureEb
// View::CheckUpdate()
#define View_CheckUpdate _ZN10coreplayer4View11CheckUpdateEv
// View::ClearStage3Ds()
#define View_ClearStage3Ds _ZN10coreplayer4View13ClearStage3DsEv
// View::CreateCanvas(int, int, PixelFormat, int)
#define View_CreateCanvas _ZN10coreplayer4View12CreateCanvasEii11PixelFormati
// View::DispatchAllStage3DEvents()
#define View_DispatchAllStage3DEvents _ZN10coreplayer4View24DispatchAllStage3DEventsEv
// View::DispatchFullScreenInteractiveAcceptedEvent()
#define View_DispatchFullScreenInteractiveAcceptedEvent _ZN10coreplayer4View42DispatchFullScreenInteractiveAcceptedEventEv
// View::DisposeStage3Ds()
#define View_DisposeStage3Ds _ZN10coreplayer4View15DisposeStage3DsEv
// View::GetRenderMode() const
#define View_GetRenderMode _ZNK10coreplayer4View13GetRenderModeEv
// View::GetStage3D(int)
#define View_GetStage3D _ZN10coreplayer4View10GetStage3DEi
// View::GetWindow()
#define View_GetWindow _ZN10coreplayer4View9GetWindowEv
// View::HandleKeyPress(FlashKey const&, bool, int*)
#define View_HandleKeyPress _ZN10coreplayer4View14HandleKeyPressERK8FlashKeybPi
// View::IsFullScreenInteractive() const
#define View_IsFullScreenInteractive _ZNK10coreplayer4View23IsFullScreenInteractiveEv
// View::MiddleMouseDown(int, int, int)
#define View_MiddleMouseDown _ZN10coreplayer4View15MiddleMouseDownEiii
// View::MiddleMouseUp(int, int, int)
#define View_MiddleMouseUp _ZN10coreplayer4View13MiddleMouseUpEiii
// View::MouseDown(int, int, int)
#define View_MouseDown _ZN10coreplayer4View9MouseDownEiii
// View::MouseMove(int, int, bool, bool)
#define View_MouseMove _ZN10coreplayer4View9MouseMoveEiibb
// View::MouseUp(int, int, int)
#define View_MouseUp _ZN10coreplayer4View7MouseUpEiii
// View::RightMouseDown(int, int, int)
#define View_RightMouseDown _ZN10coreplayer4View14RightMouseDownEiii
// View::RightMouseUp(int, int, int)
#define View_RightMouseUp _ZN10coreplayer4View12RightMouseUpEiii
// View::SetFullScreen(bool, bool)
#define View_SetFullScreen _ZN10coreplayer4View13SetFullScreenEbb
// View::SetStage3D(int, Stage3DObject ref)
#define View_SetStage3D _ZN10coreplayer4View10SetStage3DEiN4MMgc5GCAPI5GCRefIN7avmplus13Stage3DObjectEEE
// View::UpdateStage3Ds()
#define View_UpdateStage3Ds _ZN10coreplayer4View14UpdateStage3DsEv

// vmbase::SafepointHelper_RecursiveMutex::lockInSafepointGate(void*, void*)
#define vmbase_SafepointHelper_RecursiveMutex_lockInSafepointGate _ZN6vmbase30SafepointHelper_RecursiveMutex19lockInSafepointGateEPvS1_
// vmbase::SafepointRecord::m_current
#define vmbase_SafepointRecord_m_current _ZN6vmbase15SafepointRecord9m_currentE
// vmbase::VMThread::startInternal(void*)
#define vmbase_VMThread_startInternal _ZN6vmbase8VMThread13startInternalEPv

// VMPI_callWithRegistersSaved(void (*)(void*, void*), void*)
#define VMPI_callWithRegistersSaved _Z27VMPI_callWithRegistersSavedPFvPvS_ES_
// VMPI_getDaylightSavingsTA(double)
#define VMPI_getDaylightSavingsTA _Z25VMPI_getDaylightSavingsTAd
// VMPI_getLocalTimeOffset()
#define VMPI_getLocalTimeOffset _Z23VMPI_getLocalTimeOffsetv

// VP6VideoDecompressor::threadFunc(VP6VideoDecompressor*)
#define VP6VideoDecompressor_threadFunc _ZN20VP6VideoDecompressor10threadFuncEPS_

// WorkerCommon::IsSupportedImpl() const
#define WorkerCommon_IsSupportedImpl _ZNK10coreplayer12WorkerCommon15IsSupportedImplEv

// WorkerDomainCommon::IsSupportedImpl() const
#define WorkerDomainCommon_IsSupportedImpl _ZNK10coreplayer18WorkerDomainCommon15IsSupportedImplEv

// ApplyColorMap(RColorMap const*, RGBI*, int)
#define ApplyColorMap _Z13ApplyColorMapPK9RColorMapP4RGBIi
// BoxBlurPass(unsigned char*, int, unsigned char*, int, unsigned int, unsigned int, double, int)
#define BoxBlurPass _ZL11BoxBlurPassPhiS_ijjdi
// BoxBlurPassByte(unsigned char*, int, unsigned char*, int, unsigned int, unsigned int, double, int)
#define BoxBlurPassByte _ZL15BoxBlurPassBytePhiS_ijjdi
// CalcSHA256Digest(const void*, unsigned int, unsigned char*)
#define CalcSHA256Digest _Z16CalcSHA256DigestPKvjPh
// CalcStartOffset(Canvas*, SRECT const&, int*)
#define CalcStartOffset _Z15CalcStartOffsetP6CanvasRK5SRECTPi
// ClipSourceAndDestRects(int, int, Canvas*, SRECT*, SRECT*)
#define ClipSourceAndDestRects _Z22ClipSourceAndDestRectsiiP6CanvasP5SRECTS2_
// ConvertYUV12ToBGRA(ColorConverter_t*, int, int, int, int, unsigned const char*, unsigned const char*, unsigned const
// char*, SMImage_t*, long)
#define ConvertYUV12ToBGRA _Z18ConvertYUV12ToBGRAP16ColorConverter_tiiiiPKhS2_S2_P9SMImage_tl
// ConvertYUV12ToRGBASpan(ColorConverter_t*, int, int, int, int, unsigned const char*, unsigned const char*, unsigned
// const char*, unsigned int*, int, long, long)
#define ConvertYUV12ToRGBASpan _Z22ConvertYUV12ToRGBASpanP16ColorConverter_tiiiiPKhS2_S2_Pjill
// FlashVideo::CreateAndFillVideoFrame(FlashVideo::VideoFrame&, DecompressorInstance*, FlashVideo::VideoClassFactory*,
// int, int, bool)
#define CreateAndFillVideoFrame _ZN10FlashVideo23CreateAndFillVideoFrameERNS_10VideoFrameEP20DecompressorInstancePNS_17VideoClassFactoryEiib
// CreateCoreSoundDecompressor(int)
#define CreateCoreSoundDecompressor _Z27CreateCoreSoundDecompressori
// CreateStr(const char*)
#define CreateStr _Z9CreateStrPKc
// CreateURLAsEscapedMBCS(const char*, int)
#define CreateURLAsEscapedMBCS _Z22CreateURLAsEscapedMBCSPKci
// DaylightSavingTA(double)
#define DaylightSavingTA _Z16DaylightSavingTAd
// getBlurParams(double, int, blur_params_t&)
#define getBlurParams _ZL13getBlurParamsdiR13blur_params_t
// GetBoundingBox(SObject ref, SRECT*, bool, bool, bool)
#define GetBoundingBox _Z14GetBoundingBoxN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTbbb
// avmplus::GetSampler()
#define GetSampler _ZN7avmplus10GetSamplerEv
// InitGlobalsWithoutScript(CorePlayer*, ScriptPlayer ref, ScriptObject ref)
#define InitGlobalsWithoutScript _Z24InitGlobalsWithoutScriptP10CorePlayerN4MMgc5GCAPI5GCRefI12ScriptPlayerEENS3_I12ScriptObjectEE
// kApiVersionSeriesMembership
#define kApiVersionSeriesMembership _ZN7avmplus27kApiVersionSeriesMembershipE
// kApiVersionSeriesTransfer
#define kApiVersionSeriesTransfer _ZN7avmplus25kApiVersionSeriesTransferE
// LocalTZA(double)
#define LocalTZA _Z8LocalTZAd
// MakeDate(double, double)
#define MakeDate _ZN7avmplus8MakeDateEdd
// MakeDay(double, double, double)
#define MakeDay _ZN7avmplus7MakeDayEddd
// MatrixConcat(MATRIX const*, MATRIX const*, MATRIX*)
#define MatrixConcat _Z12MatrixConcatPK6MATRIXS1_PS_
// MatrixDeltaTransformPoint(MATRIX const*, SPOINT const*, SPOINT*)
#define MatrixDeltaTransformPoint _Z25MatrixDeltaTransformPointPK6MATRIXPK6SPOINTPS2_
// MatrixInvertTest(MATRIX const*, MATRIX*, CorePlayer*)
#define MatrixInvertTest _Z16MatrixInvertTestPK6MATRIXPS_P10CorePlayer
// MatrixTransformPoint(MATRIX const*, SPOINT const*, SPOINT*)
#define MatrixTransformPoint _Z20MatrixTransformPointPK6MATRIXPK6SPOINTPS2_
// MipMapHelper(unsigned const char*, int, EBitmapType, unsigned char*, int, SRECT const&, SColorTable*)
#define MipMapHelper _Z12MipMapHelperPKhi11EBitmapTypePhiRK5SRECTP11SColorTable
// PreMultiplyColor(unsigned int, unsigned int)
#define PreMultiplyColor _Z16PreMultiplyColorjj
// showAOTUncompiledABCWarning()
#define showAOTUncompiledABCWarning _Z27showAOTUncompiledABCWarningv
// MMgc::SystemDelete(void*)
#define SystemDelete _ZN4MMgc12SystemDeleteEPv
// MMgc::SystemNew(unsigned long, MMgc::FixedMallocOpts)
#define SystemNew _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE
// UnMultiplyColor(unsigned int)
#define UnMultiplyColor _Z15UnMultiplyColorj
// WeekDay(double)
#define WeekDay _ZN7avmplus7WeekDayEd
// YearFromTime(double)
#define YearFromTime _ZN7avmplus12YearFromTimeEd

// YUVtoRGBThread(unsigned char*, int, int, void*, unsigned int, unsigned int)
#define YUVtoRGBThread _Z14YUVtoRGBThreadPhiiPvjj

// SPDX-License-Identifier: GPL-3.0-or-later
// What only a headset's own system has. A game reaches this by the names of the
// libraries that look for it (Names.java), and is told that there is none.
#include <cstdint>
#define SAYS(name, answer) extern "C" __attribute__((visibility("default"))) std::intptr_t name() { return answer; }

// A real camera that records the player: games made with one Godot plug-in stop without this library.
#define NO_CAMERA(name) SAYS(name, -1)
NO_CAMERA(ovrm_ConfigureGLES) NO_CAMERA(ovrm_ConfigureVulkan) NO_CAMERA(ovrm_ConvertPoseToCameraSpace)
NO_CAMERA(ovrm_EncodeMrcFrame) NO_CAMERA(ovrm_EncodeMrcFrameWithDualTextures)
NO_CAMERA(ovrm_GetExternalCameraCalibrationRawPose) NO_CAMERA(ovrm_GetExternalCameraCount)
NO_CAMERA(ovrm_GetExternalCameraExtrinsics) NO_CAMERA(ovrm_GetExternalCameraIntrinsics)
NO_CAMERA(ovrm_GetExternalCameraName) NO_CAMERA(ovrm_GetExternalCameraPose) NO_CAMERA(ovrm_GetInitialized)
NO_CAMERA(ovrm_GetMrcActivationMode) NO_CAMERA(ovrm_GetMrcAudioSampleRate) NO_CAMERA(ovrm_GetMrcFrameImageFlipped)
NO_CAMERA(ovrm_GetMrcFrameInverseAlpha) NO_CAMERA(ovrm_GetMrcFrameSize) NO_CAMERA(ovrm_GetMrcInputVideoBufferType)
NO_CAMERA(ovrm_GetUseOverriddenExternalCameraFov) NO_CAMERA(ovrm_GetUseOverriddenExternalCameraStaticPose)
NO_CAMERA(ovrm_GetVersions) NO_CAMERA(ovrm_Initialize) NO_CAMERA(ovrm_IsMrcActivated) NO_CAMERA(ovrm_IsMrcEnabled)
NO_CAMERA(ovrm_OverrideExternalCameraFov) NO_CAMERA(ovrm_OverrideExternalCameraStaticPose)
NO_CAMERA(ovrm_ResetDefaultExternalCamera) NO_CAMERA(ovrm_SetAvailableQueueIndexVulkan)
NO_CAMERA(ovrm_SetDefaultExternalCamera) NO_CAMERA(ovrm_SetMrcActivationMode) NO_CAMERA(ovrm_SetMrcAudioSampleRate)
NO_CAMERA(ovrm_SetMrcFrameImageFlipped) NO_CAMERA(ovrm_SetMrcFrameInverseAlpha) NO_CAMERA(ovrm_SetMrcFrameSize)
NO_CAMERA(ovrm_SetMrcInputVideoBufferType) NO_CAMERA(ovrm_Shutdown) NO_CAMERA(ovrm_SyncMrcFrame)
NO_CAMERA(ovrm_Update) NO_CAMERA(ovrm_UseMrcDebugCamera)

// Meta's avatars. Their own library ends the game when it does not find the system's part.
#define NO_AVATAR(name) SAYS(name, 0)
NO_AVATAR(ovrAvatarAsset_BeginLoading) NO_AVATAR(ovrAvatarAsset_BeginLoadingLOD) NO_AVATAR(ovrAvatarAsset_GetAvatar)
NO_AVATAR(ovrAvatarAsset_GetCombinedMeshData) NO_AVATAR(ovrAvatarAsset_GetCombinedMeshIDs)
NO_AVATAR(ovrAvatarAsset_GetMaterialData) NO_AVATAR(ovrAvatarAsset_GetMeshBlendShapeCount)
NO_AVATAR(ovrAvatarAsset_GetMeshBlendShapeName) NO_AVATAR(ovrAvatarAsset_GetMeshBlendShapeVertices)
NO_AVATAR(ovrAvatarAsset_GetMeshData) NO_AVATAR(ovrAvatarAsset_GetMeshLevelOfDetail)
NO_AVATAR(ovrAvatarAsset_GetPBSMaterialData) NO_AVATAR(ovrAvatarAsset_GetSubmeshCount)
NO_AVATAR(ovrAvatarAsset_GetSubmeshLastIndex) NO_AVATAR(ovrAvatarAsset_GetTextureData)
NO_AVATAR(ovrAvatarAsset_GetType) NO_AVATAR(ovrAvatarAsset_PopulateAssetData) NO_AVATAR(ovrAvatarComponent_Count)
NO_AVATAR(ovrAvatarComponent_Get) NO_AVATAR(ovrAvatarComponent_RemoveRenderPart)
NO_AVATAR(ovrAvatarComponent_SwapRenderPart) NO_AVATAR(ovrAvatarComponent_SwapRenderPartV2)
NO_AVATAR(ovrAvatarMessage_Free) NO_AVATAR(ovrAvatarMessage_GetAssetLoaded)
NO_AVATAR(ovrAvatarMessage_GetAvatarSpecification) NO_AVATAR(ovrAvatarMessage_GetType) NO_AVATAR(ovrAvatarMessage_Pop)
NO_AVATAR(ovrAvatarPacket_BeginRecording) NO_AVATAR(ovrAvatarPacket_EndRecording) NO_AVATAR(ovrAvatarPacket_Free)
NO_AVATAR(ovrAvatarPacket_GetDurationSeconds) NO_AVATAR(ovrAvatarPacket_GetSize) NO_AVATAR(ovrAvatarPacket_Read)
NO_AVATAR(ovrAvatarPacket_Write) NO_AVATAR(ovrAvatarPose_Finalize) NO_AVATAR(ovrAvatarPose_GetBaseComponent)
NO_AVATAR(ovrAvatarPose_GetBodyComponent) NO_AVATAR(ovrAvatarPose_GetHeadRelative)
NO_AVATAR(ovrAvatarPose_GetLeftControllerComponent) NO_AVATAR(ovrAvatarPose_GetLeftHandComponent)
NO_AVATAR(ovrAvatarPose_GetRightControllerComponent) NO_AVATAR(ovrAvatarPose_GetRightHandComponent)
NO_AVATAR(ovrAvatarPose_Update3DofHands) NO_AVATAR(ovrAvatarPose_UpdateBody) NO_AVATAR(ovrAvatarPose_UpdateHands)
NO_AVATAR(ovrAvatarPose_UpdateHandsWithType) NO_AVATAR(ovrAvatarPose_UpdateVoiceVisualization)
NO_AVATAR(ovrAvatarRenderPart_GetBodyPartType) NO_AVATAR(ovrAvatarRenderPart_GetProjectorRender)
NO_AVATAR(ovrAvatarRenderPart_GetSkinnedMeshRender) NO_AVATAR(ovrAvatarRenderPart_GetSkinnedMeshRenderPBS)
NO_AVATAR(ovrAvatarRenderPart_GetSkinnedMeshRenderPBSV2) NO_AVATAR(ovrAvatarRenderPart_GetType)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBSV2_GetDirtyJoints) NO_AVATAR(ovrAvatarSkinnedMeshRenderPBSV2_GetJointTransform)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBSV2_GetPBSMaterialState) NO_AVATAR(ovrAvatarSkinnedMeshRenderPBSV2_GetTransform)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBSV2_GetVisibilityMask)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBSV2_MaterialStateChanged)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBS_GetAlbedoTextureAssetID)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBS_GetDirtyJoints) NO_AVATAR(ovrAvatarSkinnedMeshRenderPBS_GetJointTransform)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBS_GetSurfaceTextureAssetID)
NO_AVATAR(ovrAvatarSkinnedMeshRenderPBS_GetTransform) NO_AVATAR(ovrAvatarSkinnedMeshRenderPBS_GetVisibilityMask)
NO_AVATAR(ovrAvatarSkinnedMeshRender_GetBlendShapeParams) NO_AVATAR(ovrAvatarSkinnedMeshRender_GetDirtyJoints)
NO_AVATAR(ovrAvatarSkinnedMeshRender_GetJointTransform) NO_AVATAR(ovrAvatarSkinnedMeshRender_GetMaterialState)
NO_AVATAR(ovrAvatarSkinnedMeshRender_GetTransform) NO_AVATAR(ovrAvatarSkinnedMeshRender_GetVisibilityMask)
NO_AVATAR(ovrAvatarSkinnedMeshRender_MaterialStateChanged) NO_AVATAR(ovrAvatarSpecificationRequest_Create)
NO_AVATAR(ovrAvatarSpecificationRequest_Destroy) NO_AVATAR(ovrAvatarSpecificationRequest_SetCombineMeshes)
NO_AVATAR(ovrAvatarSpecificationRequest_SetControllersFlag) NO_AVATAR(ovrAvatarSpecificationRequest_SetExpressiveFlag)
NO_AVATAR(ovrAvatarSpecificationRequest_SetFallbackLookAndFeelVersion)
NO_AVATAR(ovrAvatarSpecificationRequest_SetLevelOfDetail)
NO_AVATAR(ovrAvatarSpecificationRequest_SetLookAndFeelVersion)
NO_AVATAR(ovrAvatarSpecificationRequest_SetSpecificationJson)
NO_AVATAR(ovrAvatarSpecificationRequest_SetUse3DofArmModel)
NO_AVATAR(ovrAvatarSpecification_GetAvatarSpecificationUri) NO_AVATAR(ovrAvatarSpecification_GetLevelOfDetail)
NO_AVATAR(ovrAvatarSpecification_GetLookAndFeelVersion) NO_AVATAR(ovrAvatarSpecification_GetUserHasSpecification)
NO_AVATAR(ovrAvatar_ClearCustomBasePosition) NO_AVATAR(ovrAvatar_Create) NO_AVATAR(ovrAvatar_Destroy)
NO_AVATAR(ovrAvatar_GetBodyPBSMaterialStates) NO_AVATAR(ovrAvatar_GetCombinedMeshAlphaData)
NO_AVATAR(ovrAvatar_GetDebugLines) NO_AVATAR(ovrAvatar_GetDebugTransforms)
NO_AVATAR(ovrAvatar_GetExpressiveParameters) NO_AVATAR(ovrAvatar_GetReferencedAsset)
NO_AVATAR(ovrAvatar_GetReferencedAssetCount) NO_AVATAR(ovrAvatar_Initialize) NO_AVATAR(ovrAvatar_InitializeAndroid)
NO_AVATAR(ovrAvatar_InitializeAndroidUnity) NO_AVATAR(ovrAvatar_OverrideExpressiveLogic)
NO_AVATAR(ovrAvatar_RegisterLoggingCallback) NO_AVATAR(ovrAvatar_RemoveAllGazeTargets)
NO_AVATAR(ovrAvatar_RemoveAllLights) NO_AVATAR(ovrAvatar_RemoveGazeTargets) NO_AVATAR(ovrAvatar_RemoveLights)
NO_AVATAR(ovrAvatar_RequestAvatarSpecification) NO_AVATAR(ovrAvatar_RequestAvatarSpecificationFromSpecRequest)
NO_AVATAR(ovrAvatar_SetActionUnitFalloffSpeed) NO_AVATAR(ovrAvatar_SetActionUnitOnsetSpeed)
NO_AVATAR(ovrAvatar_SetActiveCapabilities) NO_AVATAR(ovrAvatar_SetCustomBasePosition)
NO_AVATAR(ovrAvatar_SetDebugDrawContext) NO_AVATAR(ovrAvatar_SetExpressiveParameters)
NO_AVATAR(ovrAvatar_SetInternalForceASTCTextures) NO_AVATAR(ovrAvatar_SetInternalSDKVersion)
NO_AVATAR(ovrAvatar_SetLeftControllerVisibility) NO_AVATAR(ovrAvatar_SetLeftHandCustomGesture)
NO_AVATAR(ovrAvatar_SetLeftHandGesture) NO_AVATAR(ovrAvatar_SetLeftHandVisibility)
NO_AVATAR(ovrAvatar_SetLoggingLevel) NO_AVATAR(ovrAvatar_SetMaterialForRenderPartV2) NO_AVATAR(ovrAvatar_SetMaterials)
NO_AVATAR(ovrAvatar_SetRightControllerVisibility) NO_AVATAR(ovrAvatar_SetRightHandCustomGesture)
NO_AVATAR(ovrAvatar_SetRightHandGesture) NO_AVATAR(ovrAvatar_SetRightHandVisibility)
NO_AVATAR(ovrAvatar_SetVisemeMultiplier) NO_AVATAR(ovrAvatar_SetVisemes) NO_AVATAR(ovrAvatar_Shutdown)
NO_AVATAR(ovrAvatar_UpdateGazeTargets) NO_AVATAR(ovrAvatar_UpdateLights) NO_AVATAR(ovrAvatar_UpdatePoseFromPacket)
NO_AVATAR(ovrAvatar_UpdateWorldTransform)

// Meta's Interaction SDK counts what games use it for, with a part of the system it does not
// check for. This takes any count and keeps none: whatever it is asked for, it hands out itself.
// Versions after the third may ask for more than that, and do check.
namespace {
extern const void* const counter;
const void* take() { return &counter; }
using Take = decltype(&take);
constexpr Take functions[]{take, take, take, take, take, take, take, take, take, take, take, take, take, take, take, take,
                           take, take, take, take, take, take, take, take, take, take, take, take, take, take, take, take};
const void* const counter = functions;
}  // namespace
extern "C" __attribute__((visibility("default"))) const void* createTelemetryHandler(int version) {
  return version <= 3 ? &counter : nullptr;
}
extern "C" __attribute__((visibility("default"))) void destroyTelemetryHandler(int, const void*) {}
extern "C" __attribute__((visibility("default"))) void destroyTelemetryEvent(long, const void*) {}

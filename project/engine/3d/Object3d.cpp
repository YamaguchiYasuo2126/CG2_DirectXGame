#include "Object3d.h"

#include <cassert>
#include <cmath>

#include "DirectXCommon.h"
#include "DirectXResource.h"
#include "Object3dRenderer.h"
#include "Model.h"
#include "ModelManager.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

void Object3d::Initialize(Object3dRenderer* renderer,
	const std::string& objectName, bool enableBlend) {
	// 配置だけを準備する。モデルファイルの読み込みや共有PSOの作成は管理クラスに任せる。
	assert(renderer != nullptr && renderer->GetDirectXCommon() != nullptr);
	renderer_ = renderer;
	dxCommon_ = renderer_->GetDirectXCommon();
	objectName_ = objectName;
	enableBlend_ = enableBlend;
	CreateConstantBuffers();
}

void Object3d::SetModel(const std::string& filePath) {
	// 検索だけを行い、ここでは新規ロードしない。未登録パスなら描画しない状態になる。
	model_ = ModelManager::GetInstance()->FindModel(filePath);
}

void Object3d::Finalize() {
	model_ = nullptr; // Modelの所有者はModelManager。ここでは破棄しない。
	directionalLightResource_.Reset();
	wvpResource_.Reset();
	renderer_ = nullptr;
	wvpData_ = nullptr;
	directionalLightData_ = nullptr;
	dxCommon_ = nullptr;
}

void Object3d::Update() {
	// Worldはモデル空間→ワールド空間、WVPはさらにカメラ・投影まで合成した変換。
	const Matrix4x4 worldMatrix = MatrixUtility::MakeAffineMatrix(transform_.scale, transform_.rotate, transform_.translate);
	wvpData_->WVP = MatrixUtility::Multiply(worldMatrix, viewProjection_);
	wvpData_->World = worldMatrix;
}

void Object3d::Draw(D3D12_GPU_VIRTUAL_ADDRESS transformationAddress) {
	// 未指定の見た目は描かない。初期化後にSetModelする使い方や、一時的な解除を許可する。
	if (model_ == nullptr) { return; }
	ID3D12GraphicsCommandList* commandList = dxCommon_->GetCommandList();
	// RootSignatureとTopologyは描画群のBeginDrawで設定済み。必要な場合だけPSOを変更する。
	renderer_->SetBlendEnabled(enableBlend_);
	// RootParameter 1の行列だけは、既存の障害物描画から外部GPUアドレスで差し替えられる。
	commandList->SetGraphicsRootConstantBufferView(1,
		transformationAddress != 0 ? transformationAddress : wvpResource_->GetGPUVirtualAddress());
	// RootParameter 3はピクセルシェーダー用の平行光源。
	commandList->SetGraphicsRootConstantBufferView(3, directionalLightResource_->GetGPUVirtualAddress());

	// 頂点・マテリアル・テクスチャの設定とDrawCallは、見た目を所有するModelへ委譲する。
	model_->Draw();
}

void Object3d::DrawImGui()
{
#ifdef USE_IMGUI
	ImGui::Begin("Settings");
	// 同じモデル・表示名でも、配置ごとに独立した操作対象として扱う。
	ImGui::PushID(this);
	if (ImGui::CollapsingHeader(objectName_.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::DragFloat3("Translate", &transform_.translate.x, 0.01f);
		ImGui::DragFloat3("Rotate (rad)", &transform_.rotate.x, 0.01f);
		ImGui::DragFloat3("Scale", &transform_.scale.x, 0.01f, 0.01f, 100.0f);

		// 配置編集とは異なり、以下のマテリアル編集は同じModelを使う全配置へ影響する。
		if (model_ != nullptr) { model_->DrawImGui(); }
	}

	if (ImGui::CollapsingHeader("Light")) {
		ImGui::ColorEdit4("Color", &directionalLightData_->color.x);
		ImGui::DragFloat3("Direction", &directionalLightData_->direction.x, 0.01f, -1.0f, 1.0f);
		// 方向ベクトルの長さで照明の強さが変わらないよう正規化する。ゼロ長の除算は避ける。
		const float length = std::sqrt(
			directionalLightData_->direction.x * directionalLightData_->direction.x +
			directionalLightData_->direction.y * directionalLightData_->direction.y +
			directionalLightData_->direction.z * directionalLightData_->direction.z);
		if (length > 0.0f) {
			directionalLightData_->direction.x /= length;
			directionalLightData_->direction.y /= length;
			directionalLightData_->direction.z /= length;
		}
		ImGui::DragFloat("Intensity", &directionalLightData_->intensity, 0.01f);
	}
	ImGui::PopID();
	ImGui::End();
#endif
}


void Object3d::CreateConstantBuffers() {
	// Map先を保持するUPLOADバッファ。毎フレームUpdateで行列を書き換える。
	wvpResource_ = DirectXResource::CreateBufferResource(dxCommon_->GetDevice(), sizeof(TransformationMatrix));
	wvpResource_->Map(0, nullptr, reinterpret_cast<void**>(&wvpData_));
	wvpData_->WVP = MatrixUtility::MakeIdentity4x4();
	wvpData_->World = MatrixUtility::MakeIdentity4x4();

	// 見た目が同じでも、光源設定は現在のObject3dごとに独立して保持する。
	directionalLightResource_ = DirectXResource::CreateBufferResource(dxCommon_->GetDevice(), sizeof(DirectionalLight));
	directionalLightResource_->Map(0, nullptr, reinterpret_cast<void**>(&directionalLightData_));
	directionalLightData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
	directionalLightData_->direction = { 0.0f, -1.0f, 0.0f };
	directionalLightData_->intensity = 1.0f;
}

#include "Model.h"

#include <cassert>
#include <cmath>
#include <cstring>
#include "DirectXCommon.h"
#include "DirectXResource.h"
#include "MatrixUtility.h"
#include "ModelCommon.h"
#include "ModelLoader.h"
#include "TextureManager.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

void Model::Initialize(ModelCommon* modelCommon, const std::string& modelName,
	const std::string& modelDirectory) {
	assert(modelCommon != nullptr && modelCommon->GetDirectXCommon() != nullptr);
	modelCommon_ = modelCommon;
	dxCommon_ = modelCommon_->GetDirectXCommon();
	modelName_ = modelName;
	modelDirectory_ = modelDirectory;
	// 読み込んだメッシュとマテリアル構成が、後続のGPUバッファ数と画像の参照先を決める。
	CreateVertexBuffer();
	CreateMaterials();
	LoadTextures();
}

void Model::Finalize() {
	// Model所有のバッファのみ解放する。共有画像と共通基盤の寿命はそれぞれの管理者に任せる。
	meshResources_.clear();
	materialResources_.clear();
	modelData_ = {};
	modelCommon_ = nullptr;
	dxCommon_ = nullptr;
}

void Model::Update() {
	// 同じModelを使う全Object3dでマテリアルとUV設定を共有する。
	for (MaterialGpuResource& material : materialResources_) {
		material.materialData->uvTransform = MatrixUtility::MakeAffineMatrix(
			material.uvTransform.scale, material.uvTransform.rotate, material.uvTransform.translate);
	}
}

void Model::Draw() const {
	auto* commandList = dxCommon_->GetCommandList();
	// 材質が切り替わる単位でメッシュを描く。Model自体は配置用の行列を上書きしない。
	for (uint32_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];
		assert(mesh.materialIndex < materialResources_.size());
		const auto& meshResource = meshResources_[meshIndex];
		const auto& material = materialResources_[mesh.materialIndex];
		// RootParameter 0はPSのマテリアル、2は画像。行列(1)と光源(3)はObject3d側で設定済み。
		commandList->IASetVertexBuffers(0, 1, &meshResource.vertexBufferView);
		commandList->SetGraphicsRootConstantBufferView(0, material.materialResource->GetGPUVirtualAddress());
		commandList->SetGraphicsRootDescriptorTable(2,
			TextureManager::GetInstance()->GetSrvHandleGPU(material.textureIndex));
		commandList->DrawInstanced(static_cast<UINT>(mesh.vertices.size()), 1, 0, 0);
	}
}

void Model::DrawImGui() {
#ifdef USE_IMGUI
	// ウィンドウとObject3dごとのIDは呼び出し側が用意する。ここでは材質単位のIDを追加する。
	if (ImGui::TreeNode("Materials")) {
		static constexpr const char* kLightingModeNames[] = { "Lighting None", "Lambert", "Half Lambert" };
		for (uint32_t materialIndex = 0; materialIndex < materialResources_.size(); ++materialIndex) {
			MaterialGpuResource& material = materialResources_[materialIndex];
			const std::string& materialName = modelData_.materials[materialIndex].name;
			ImGui::PushID(static_cast<int>(materialIndex));
			if (ImGui::TreeNode(materialName.empty() ? "Material" : materialName.c_str())) {
				// 照明モードと色はMap済み定数バッファへ直接、UV編集値は次のUpdateで行列へ反映。
				int lightingMode = material.materialData->lightingMode;
				if (ImGui::Combo("Lighting", &lightingMode, kLightingModeNames, IM_ARRAYSIZE(kLightingModeNames))) {
					material.materialData->lightingMode = lightingMode;
				}
				ImGui::ColorEdit4("Color", &material.materialData->color.x);
				ImGui::DragFloat2("UV Translate", &material.uvTransform.translate.x, 0.01f);
				ImGui::DragFloat2("UV Scale", &material.uvTransform.scale.x, 0.01f, 0.01f, 100.0f);
				ImGui::SliderAngle("UV Rotate", &material.uvTransform.rotate.z);
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		ImGui::TreePop();
	}
#endif
}

void Model::CreateMaterials() {
	// 色やUVはModelの共有状態。配置ごとに変えたいTransformとは所有場所を分ける。
	materialResources_.resize(modelData_.materials.size());
	for (MaterialGpuResource& material : materialResources_) {
		material.materialResource = DirectXResource::CreateBufferResource(dxCommon_->GetDevice(), sizeof(Material));
		// Map先を保持し、ImGuiとUpdateから同じ定数バッファを書き換えられるようにする。
		material.materialResource->Map(0, nullptr, reinterpret_cast<void**>(&material.materialData));
		material.materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		material.materialData->lightingMode = static_cast<int32_t>(LightingMode::HalfLambert);
		material.materialData->uvTransform = MatrixUtility::MakeIdentity4x4();
	}
}

void Model::LoadTextures() {
	auto* textureManager = TextureManager::GetInstance();
	// 別モデルのマテリアルが同じ画像を指定していても、画像のロードとSRV生成は一度だけ。
	for (uint32_t i = 0; i < modelData_.materials.size(); ++i) {
		const std::string& path = modelData_.materials[i].textureFilePath;
		textureManager->LoadTexture(path);
		materialResources_[i].textureIndex = textureManager->GetTextureIndexByFilePath(path);
	}
}

void Model::CreateVertexBuffer() {
	// 手続き生成とOBJ読み込みのどちらも、以後は同じModelData/描画経路として扱う。
	if (modelName_ == "sphere") {
		CreateSphereVertices();
	}
	else {
		modelData_ = ModelLoader::LoadObjFile(modelDirectory_, modelName_);
	}

	// CPU側とGPU側を同じメッシュ番号で対応付け、Draw時の検索や再構築を不要にする。
	meshResources_.resize(modelData_.meshes.size());
	for (uint32_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];
		MeshGpuResource& meshResource = meshResources_[meshIndex];
		meshResource.vertexResource = DirectXResource::CreateBufferResource(dxCommon_->GetDevice(), sizeof(VertexData) * mesh.vertices.size());
		meshResource.vertexBufferView.BufferLocation = meshResource.vertexResource->GetGPUVirtualAddress();
		meshResource.vertexBufferView.SizeInBytes = static_cast<UINT>(sizeof(VertexData) * mesh.vertices.size());
		meshResource.vertexBufferView.StrideInBytes = sizeof(VertexData);

		// メッシュの形状は初期化時に一度コピーし、配置の変更では頂点バッファを作り直さない。
		VertexData* vertexData = nullptr;
		meshResource.vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		std::memcpy(vertexData, mesh.vertices.data(), sizeof(VertexData) * mesh.vertices.size());
	}
}

void Model::CreateSphereVertices() {
	// 経度方向を32、緯度方向を16に分割し、各区画を2枚（6頂点）の三角形へ展開する。
	constexpr uint32_t kSubdivisionX = 32;
	constexpr uint32_t kSubdivisionY = 16;
	constexpr float kPi = 3.14159265f;

	modelData_ = {};
	modelData_.materials.push_back({ "Sphere Material", "resources/uvChecker.png" });
	modelData_.meshes.push_back({ "Sphere", {}, 0 });
	// 単一マテリアル・単一メッシュの単位球。大きさと位置はObject3dのTransformで決める。
	MeshData& sphere = modelData_.meshes.back();
	sphere.vertices.reserve(kSubdivisionX * kSubdivisionY * 6);

	for (uint32_t y = 0; y < kSubdivisionY; ++y) {
		// Vを0～1、緯度角phiを0～piへ対応させ、区画上下の境界を求める。
		const float v0 = static_cast<float>(y) / static_cast<float>(kSubdivisionY);
		const float v1 = static_cast<float>(y + 1) / static_cast<float>(kSubdivisionY);
		const float phi0 = v0 * kPi;
		const float phi1 = v1 * kPi;
		for (uint32_t x = 0; x < kSubdivisionX; ++x) {
			// Uを0～1、経度角thetaを0～2piへ対応させ、一周分の区画を作る。
			const float u0 = static_cast<float>(x) / static_cast<float>(kSubdivisionX);
			const float u1 = static_cast<float>(x + 1) / static_cast<float>(kSubdivisionX);
			const float theta0 = u0 * 2.0f * kPi;
			const float theta1 = u1 * 2.0f * kPi;
			auto makeVertex = [](float phi, float theta, float u, float v) {
				// 半径1の球なので、原点から頂点への方向がそのまま外向きの単位法線になる。
				const Vector3 normal = { std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta) };
				return VertexData{ { normal.x, normal.y, normal.z, 1.0f }, { u, v }, normal };
			};

			const VertexData topLeft = makeVertex(phi0, theta0, u0, v0);
			const VertexData topRight = makeVertex(phi0, theta1, u1, v0);
			const VertexData bottomLeft = makeVertex(phi1, theta0, u0, v1);
			const VertexData bottomRight = makeVertex(phi1, theta1, u1, v1);
			// 隣接する2三角形で四角い区画を覆う。巻き順は3D用の背面カリング設定と対応する。
			sphere.vertices.insert(sphere.vertices.end(), { topLeft, topRight, bottomLeft, topRight, bottomRight, bottomLeft });
		}
	}
}

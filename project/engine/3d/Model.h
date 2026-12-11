#pragma once

#include <d3d12.h>
#include <wrl.h>
#include <cstdint>
#include <string>
#include <vector>
#include "Material.h"
#include "ModelData.h"
#include "Transform.h"

class DirectXCommon;
class ModelCommon;

// 見た目（メッシュ・マテリアル・テクスチャ番号）を所有し、配置情報は持たない。
class Model {
public:
	// 共有はポインタ参照で行う。GPUバッファとMap先を誤って複製しないようコピーは禁止。
	Model() = default;
	Model(const Model&) = delete;
	Model& operator=(const Model&) = delete;

	// TextureManagerのアップロード記録中に読み込む。共通部の所有権は受け取らない。
	// modelNameはOBJのファイル名、modelDirectoryはその格納先。"sphere"は手続き生成用。
	void Initialize(ModelCommon* modelCommon, const std::string& modelName,
		const std::string& modelDirectory = "resources");
	// 利用するObject3dの終了とGPU完了待ちの後、ModelCommonより先に解放する。
	void Finalize();
	// 共有するUV変換を更新する。描画前にModelごとに一度呼ぶ。
	void Update();
	// Object3dが行列と光源を設定した後で、見た目に関するコマンドを記録する。
	void Draw() const;
	// 呼び出し側のImGuiツリー内へマテリアル編集UIを追加する。変更は共有先すべてに影響する。
	void DrawImGui();

private:
	void CreateVertexBuffer(); // OBJまたは球の頂点を用意し、メッシュごとのGPUバッファへコピー。
	void CreateSphereVertices(); // 単位球の三角形・UV・法線をCPU側のModelDataへ生成。
	void CreateMaterials(); // マテリアルごとの定数バッファを作成し、色・照明・UV行列を初期化。
	void LoadTextures(); // 画像本体はTextureManagerへ登録し、描画用の登録番号だけを保存。

	// ModelData::meshesと同じ添字で対応する、1回のDrawに使うGPU頂点情報。
	struct MeshGpuResource {
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource; // 全共有Object3dで使う頂点バッファ本体。
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView{}; // GPUアドレス・全バイト数・頂点の間隔を記録。
	};
	// 複数メッシュが同じmaterialIndexを持つ場合、この定数バッファと画像番号を共用する。
	struct MaterialGpuResource {
		Microsoft::WRL::ComPtr<ID3D12Resource> materialResource;
		Material* materialData = nullptr; // materialResourceのMap先。直接deleteしない。
		uint32_t textureIndex = 0; // テクスチャ本体はTextureManagerが所有する。
		Transform uvTransform{{1.0f, 1.0f, 1.0f}, {}, {}}; // UV編集値。UpdateでGPU用の行列へ変換。
	};

	ModelCommon* modelCommon_ = nullptr; // ModelManagerから借用。
	DirectXCommon* dxCommon_ = nullptr; // ModelCommonから取得した描画基盤。Modelでは破棄しない。
	ModelData modelData_; // 読み込み/生成したCPU側の頂点、メッシュ構成、画像パスを保持。
	std::vector<MeshGpuResource> meshResources_; // modelData_.meshesの並びと対応。
	std::vector<MaterialGpuResource> materialResources_; // modelData_.materialsの並びと対応。
	std::string modelName_; // OBJファイル名、または手続き生成を表す"sphere"。
	std::string modelDirectory_; // OBJ/MTLと、それらが参照する画像の基点ディレクトリ。
};

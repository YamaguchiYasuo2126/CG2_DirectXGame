#pragma once

#include <d3d12.h>
#include <wrl.h>
#include <string>
#include "MatrixUtility.h"
#include "Transform.h"
#include "TransformationMatrix.h"
#include "DirectionalLight.h"

class DirectXCommon;
class Object3dRenderer;
class Model;

// 配置・行列・光源を持つ3Dオブジェクト。見た目は借用したModelへ委譲する。
class Object3d {
public:
	// 配置ごとのGPUバッファは別々に確保する。見た目の共有はコピーでなくSetModelで行う。
	Object3d() = default;
	Object3d(const Object3d&) = delete;
	Object3d& operator=(const Object3d&) = delete;

	// rendererは借用、objectNameはImGuiの表示名。enableBlend=trueは加算合成を選ぶ。
	// モデルはここでは読み込まず、ModelManagerへ登録してからSetModelで関連付ける。
	void Initialize(Object3dRenderer* renderer, const std::string& objectName = "Object3d",
		bool enableBlend = true);
	// GPU完了待ちの後、ModelManagerとObject3dRendererより先に個別バッファを解放する。
	void Finalize();
	// 現在のTransformとカメラのViewProjectionから、World/WVP定数バッファを更新する。
	void Update();
	// BeginDraw後に呼ぶ。0は自身の行列、非0は既存の障害物用外部行列。
	void Draw(D3D12_GPU_VIRTUAL_ADDRESS transformationAddress = 0);
	// 配置と光源を編集し、借用Modelのマテリアル編集UIも表示する。
	void DrawImGui();

	// 1つのModelを複数Object3dで共有可能。ModelはObject3dより長く生存させる。
	void SetModel(Model* model) { model_ = model; }
	// 読み込み済みのパスから検索する。未登録ならモデル未指定（nullptr）になる。
	void SetModel(const std::string& filePath);
	// 借用中の見た目を返す。未指定の場合はnullptrで、Drawは何もしない。
	Model* GetModel() const { return model_; }
	// カメラ側で計算したView×Projectionを受け取り、次のUpdateでWorldと合成する。
	void SetViewProjectionMatrix(const Matrix4x4& viewProjection) { viewProjection_ = viewProjection; }
	// Transformの変更はこのObject3dだけに影響し、同じModelを使う他の配置とは独立する。
	void SetTransform(const Transform& transform) { transform_ = transform; }
	const Transform& GetTransform() const { return transform_; }
	// 各軸の倍率。モデルの元の頂点データは変更せず、World行列で拡縮する。
	void SetScale(const Vector3& scale) { transform_.scale = scale; }
	// X/Y/Z軸の回転角（rad）。画面UIの角度表示単位とは区別する。
	void SetRotate(const Vector3& rotate) { transform_.rotate = rotate; }
	// ワールド空間での配置座標。Spriteの画面ピクセル座標とは単位系が異なる。
	void SetTranslate(const Vector3& translate) { transform_.translate = translate; }
	// 現在の配置値を参照で返す。書き換えはsetterを経由し、UpdateでGPUへ反映する。
	const Vector3& GetScale() const { return transform_.scale; }
	const Vector3& GetRotate() const { return transform_.rotate; }
	const Vector3& GetTranslate() const { return transform_.translate; }

private:
	// 見た目のバッファはModelが持つため、ここでは行列と平行光源の定数バッファだけを作る。
	void CreateConstantBuffers();

	DirectXCommon* dxCommon_ = nullptr; // Rendererから取得する描画基盤。所有・破棄はしない。
	Object3dRenderer* renderer_ = nullptr; // 描画ルールの共有先。個々のオブジェクトではPSOを作らない。
	Model* model_ = nullptr; // 借用。Object3d::Finalizeでは解放しない。
	Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource_; // この配置専用のWorld/WVP行列。
	TransformationMatrix* wvpData_ = nullptr; // Map先。直接deleteしない。
	Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource_; // 現段階では配置ごとに所有する光源。
	DirectionalLight* directionalLightData_ = nullptr; // 平行光源定数バッファのMap先。
	std::string objectName_; // ImGuiの表示用。モデルのファイルパスや検索キーではない。
	bool enableBlend_ = true; // Draw時に選択するPSOの種類（false=不透明、true=加算合成）。
	// 従来のPlaneの向きを維持する。個別モデルの初期配置はGameApplicationで指定。
	Transform transform_{{1.0f, 1.0f, 1.0f}, {0.0f, 3.14159265f, 0.0f}, {}};
	Matrix4x4 viewProjection_ = MatrixUtility::MakeIdentity4x4(); // カメラから受け取る共通のView×Projection。
};

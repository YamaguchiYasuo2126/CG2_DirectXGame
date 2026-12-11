#pragma once

class DirectXCommon;

// モデルのGPUリソース作成に使う共通の描画基盤。描画ルールはObject3dRendererが担当。
class ModelCommon {
public:
	// ModelManagerの初期化時に、初期化済みDirectXCommonへの参照だけを登録する。
	void Initialize(DirectXCommon* dxCommon);
	// 全Modelの解放後に借用関係を解除する。DirectXCommon自体のFinalizeは呼ばない。
	void Finalize();
	// Modelが頂点/定数バッファを作成・描画するための基盤を返す。Release/deleteは禁止。
	DirectXCommon* GetDirectXCommon() const { return dxCommon_; }

private:
	DirectXCommon* dxCommon_ = nullptr; // 借用のみ。new/deleteしない。
};

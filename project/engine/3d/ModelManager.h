#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include "Model.h"
#include "ModelCommon.h"

class DirectXCommon;

// ファイルパスごとにModelを一つだけ所有する。利用者へ返すポインタは借用。
class ModelManager {
public:
	// 初回だけ生成する。Finalize後の再取得は、未初期化の新しいインスタンスを返す。
	static ModelManager* GetInstance();
	// DirectXとTextureManagerの初期化後に呼ぶ。ModelCommonもここで初期化する。
	void Initialize(DirectXCommon* dxCommon);
	// 全Object3dの終了・GPU完了後、TextureManagerとDirectXの終了前に呼ぶ。
	static void Finalize();

	// パスは作業ディレクトリ基準（例: resources/plane.obj）、または絶対パス。
	// 新規読み込みはリソース転送の記録中に行う。読み込み済みなら何もしない。
	void LoadModel(const std::string& filePath);
	// 未登録ならnullptr。返したModelはFinalizeまで有効で、呼び出し元でdeleteしない。
	Model* FindModel(const std::string& filePath) const;
	// 全Modelの共有マテリアル・UV変換を、描画前に一度更新する。
	void Update();
	// 同一パスへの読み込み要求は数えず、登録されているModelの種類数を返す。
	std::size_t GetModelCount() const { return models_.size(); }

	// OBJファイルを持たない既存の手続き生成モデル用。
	static constexpr const char* kSphereModelPath = "builtin:sphere";

private:
	// モデルキャッシュの所有者を一つに限定し、利用者による生成・コピー・直接破棄を防ぐ。
	ModelManager() = default;
	~ModelManager() = default;
	ModelManager(const ModelManager&) = delete;
	ModelManager& operator=(const ModelManager&) = delete;

	static std::string NormalizeKey(const std::string& filePath); // ファイルパスを統一し、組み込みキーは維持。
	static ModelManager* instance_; // Finalizeで全キャッシュと共に破棄し、nullptrへ戻す。
	ModelCommon modelCommon_; // モデルの生成基盤もマネージャが所有する。
	// キーは正規化したパス、値は所有するModel。個別削除せず、借用ポインタの寿命を保証する。
	std::map<std::string, std::unique_ptr<Model>> models_;
};

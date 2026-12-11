#include "ModelManager.h"

#include <filesystem>
#include <stdexcept>
#include <utility>
#include "ConvertString.h"
#include "DirectXCommon.h"

ModelManager* ModelManager::instance_ = nullptr;

ModelManager* ModelManager::GetInstance() {
	if (instance_ == nullptr) { instance_ = new ModelManager(); }
	return instance_;
}

void ModelManager::Initialize(DirectXCommon* dxCommon) {
	// 初期化前のデバイスや二重初期化は、Debug/Releaseを問わず例外で検出する。
	if (dxCommon == nullptr || dxCommon->GetDevice() == nullptr ||
		modelCommon_.GetDirectXCommon() != nullptr) {
		throw std::logic_error("ModelManager needs an initialized DirectXCommon and only one Initialize call");
	}
	modelCommon_.Initialize(dxCommon);
}

void ModelManager::Finalize() {
	// 呼び出し側が利用者の終了とGPU完了を保証した後、依存する側から順に解放する。
	if (instance_ == nullptr) { return; }
	for (const auto& [path, model] : instance_->models_) {
		model->Finalize();
	}
	// 先に全Modelの参照先・GPUバッファを片付けてから、ModelCommonを終了する。
	instance_->models_.clear();
	instance_->modelCommon_.Finalize();
	delete instance_;
	instance_ = nullptr;
}

std::string ModelManager::NormalizeKey(const std::string& filePath) {
	if (filePath.empty()) { throw std::invalid_argument("Model path must not be empty"); }
	// 組み込み形状の識別子を、Windowsのファイルパスとして解釈しない。
	if (filePath == kSphereModelPath) { return filePath; }
	// TextureManagerと同様、相対表記や区切り文字の違いを同じキーにそろえる。
	return ConvertString(std::filesystem::absolute(std::filesystem::path(ConvertString(filePath)))
		.lexically_normal().generic_wstring());
}

void ModelManager::LoadModel(const std::string& filePath) {
	auto* dxCommon = modelCommon_.GetDirectXCommon();
	if (dxCommon == nullptr) { throw std::logic_error("ModelManager is not initialized"); }
	const std::string key = NormalizeKey(filePath);
	// 読み込み済みならGPUバッファも画像も追加しない。転送記録外でも既存モデルは再指定できる。
	if (models_.contains(key)) { return; }
	if (!dxCommon->IsResourceUploadInProgress()) {
		throw std::logic_error("BeginResourceUpload must precede loading a new model");
	}

	// 登録前の一時所有者。初期化が例外で失敗しても、このModelは自動的に破棄される。
	auto model = std::make_unique<Model>();
	if (key == kSphereModelPath) {
		model->Initialize(&modelCommon_, "sphere");
	} else {
		const std::filesystem::path path(ConvertString(key));
		if (!std::filesystem::is_regular_file(path)) {
			throw std::runtime_error("Model file not found: " + filePath);
		}
		// ディレクトリを含むキーで管理するので、別フォルダの同名OBJも区別できる。
		model->Initialize(&modelCommon_, ConvertString(path.filename().wstring()),
			ConvertString(path.parent_path().generic_wstring()));
	}
	// 初期化に失敗したモデルは登録しない。Model本体のアドレスは追加登録でも変化しない。
	models_.emplace(key, std::move(model));
}

Model* ModelManager::FindModel(const std::string& filePath) const {
	if (modelCommon_.GetDirectXCommon() == nullptr) {
		throw std::logic_error("ModelManager is not initialized");
	}
	// LoadModelと同じキー化を行う。operator[]を使わず、未登録検索で空の要素を増やさない。
	const auto it = models_.find(NormalizeKey(filePath));
	return it != models_.end() ? it->second.get() : nullptr;
}

void ModelManager::Update() {
	if (modelCommon_.GetDirectXCommon() == nullptr) {
		throw std::logic_error("ModelManager is not initialized");
	}
	// 同じモデルを使う配置が何個あっても、共有マテリアルの更新はモデルごとに一回だけ。
	for (const auto& [path, model] : models_) {
		model->Update();
	}
}

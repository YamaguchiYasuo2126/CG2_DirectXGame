#include "Sprite.h"
#include "DirectXCommon.h"
#include "DirectXResource.h"
#include "MatrixUtility.h"
#include "SpriteRenderer.h"
#include "TextureManager.h"
#include "ConvertString.h"

#include <cassert>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <stdexcept>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

void Sprite::Initialize(SpriteRenderer* spriteRenderer, const std::string& textureFilePath) {
    // 画像は新規ロードせず登録済みの番号を取得する。GPUバッファだけをSpriteごとに作る。
    assert(spriteRenderer != nullptr && spriteRenderer->GetDirectXCommon() != nullptr);
    SetTexture(textureFilePath);
    // 指定がなければ元画像のピクセルサイズで表示。呼び出し側のSetSizeで変更できる。
    size_ = textureSize_;
    spriteRenderer_ = spriteRenderer;
    DirectXCommon* dxCommon = spriteRenderer_->GetDirectXCommon();


    // 頂点バッファの作成とデータ書き込み
    // Sprite用の頂点リソースを作る（4頂点分）
    vertexResourceSprite_ = DirectXResource::CreateBufferResource(dxCommon->GetDevice(), sizeof(VertexData) * 4);

    // 頂点バッファビューを作成する
    vertexBufferViewSprite_.BufferLocation = vertexResourceSprite_->GetGPUVirtualAddress();
    // VBVのサイズ指定4頂点分
    vertexBufferViewSprite_.SizeInBytes = sizeof(VertexData) * 4;
    vertexBufferViewSprite_.StrideInBytes = sizeof(VertexData);

    // 毎フレーム頂点を更新できるよう、CPUからアクセスするMap先を保持する。
    vertexResourceSprite_->Map(0, nullptr, reinterpret_cast<void**>(&vertexDataSprite_));

    // 1x1の単位四角形。表示サイズは頂点ではなく、Updateのスケールで指定する。
    vertexDataSprite_[0].position = { 0.0f, 1.0f, 0.0f, 1.0f }; // 左下 (Index: 0)
    vertexDataSprite_[0].texcoord = { 0.0f, 1.0f };
    vertexDataSprite_[0].normal = { 0.0f, 0.0f, -1.0f };
    vertexDataSprite_[1].position = { 0.0f, 0.0f, 0.0f, 1.0f };   // 左上 (Index: 1)
    vertexDataSprite_[1].texcoord = { 0.0f, 0.0f };
    vertexDataSprite_[1].normal = { 0.0f, 0.0f, -1.0f };
    vertexDataSprite_[2].position = { 1.0f, 1.0f, 0.0f, 1.0f }; // 右下 (Index: 2)
    vertexDataSprite_[2].texcoord = { 1.0f, 1.0f };
    vertexDataSprite_[2].normal = { 0.0f, 0.0f, -1.0f };
    vertexDataSprite_[3].position = { 1.0f, 0.0f, 0.0f, 1.0f }; // 右上 (Index: 3)
    vertexDataSprite_[3].texcoord = { 1.0f, 0.0f };
    vertexDataSprite_[3].normal = { 0.0f, 0.0f, -1.0f };

    // Indexは6つ必要なので、要素数を6
    indexResourceSprite_ = DirectXResource::CreateBufferResource(dxCommon->GetDevice(), sizeof(uint32_t) * 6);

    // IndexBufferView (IBV) の設定
    indexBufferViewSprite_.BufferLocation = indexResourceSprite_->GetGPUVirtualAddress();
    indexBufferViewSprite_.SizeInBytes = sizeof(uint32_t) * 6;
    indexBufferViewSprite_.Format = DXGI_FORMAT_R32_UINT;

    // データを書き込むためにMapする
    indexResourceSprite_->Map(0, nullptr, reinterpret_cast<void**>(&indexDataSprite_));

    // インデックスデータの設定（三角形2枚分の頂点番号を指定）
    // 1枚目の三角形
    indexDataSprite_[0] = 0; // 左下
    indexDataSprite_[1] = 1; // 左上
    indexDataSprite_[2] = 2; // 右下
    // 2枚目の三角形
    indexDataSprite_[3] = 1; // 左上
    indexDataSprite_[4] = 3; // 右上
    indexDataSprite_[5] = 2; // 右下

    // TransformationMatrix（行列）バッファの作成
    // 行列1つ分のリソースを作る
    transformationMatrixResourceSprite_ = DirectXResource::CreateBufferResource(dxCommon->GetDevice(), sizeof(TransformationMatrix));

    // データを書き込むためにMapする
    transformationMatrixResourceSprite_->Map(0, nullptr, reinterpret_cast<void**>(&transformationMatrixDataSprite_));

    // 初期値として単位行列を書き込んでおく
    transformationMatrixDataSprite_->WVP = MatrixUtility::MakeIdentity4x4();
    transformationMatrixDataSprite_->World = MatrixUtility::MakeIdentity4x4();

    // 個別の色とUV行列を持たせるため、画像を共有していてもマテリアルは別に確保する。
    materialResourceSprite_ = DirectXResource::CreateBufferResource(dxCommon->GetDevice(), sizeof(Material));

    // データを書き込むためにMapする
    materialResourceSprite_->Map(0, nullptr, reinterpret_cast<void**>(&materialDataSprite_));

    // 色は白を設定しておく
    materialDataSprite_->color = { 1.0f, 1.0f, 1.0f, 1.0f };

    // SpriteはLightingしないのでfalseを設定する
    materialDataSprite_->lightingMode = static_cast<int32_t>(LightingMode::None);

    // UVTransform行列を単位行列で初期化
    materialDataSprite_->uvTransform = MatrixUtility::MakeIdentity4x4();
}

const Vector4& Sprite::GetColor() const {
    // 別の色変数は持たず、描画に使う定数バッファ内の値をそのまま返す。
    assert(materialDataSprite_ != nullptr);
    return materialDataSprite_->color;
}

void Sprite::SetTexture(const std::string& textureFilePath) {
    // 未登録パスの検出はTextureManagerに任せる。描画中に新規転送は行わない。
    textureIndex_ = TextureManager::GetInstance()->GetTextureIndexByFilePath(textureFilePath);
    AdjustTextureSize();
}

void Sprite::AdjustTextureSize() {
    // 画像を切り替えた際、以前の画像サイズに由来する切り取り範囲を持ち越さない。
    const auto& metadata = TextureManager::GetInstance()->GetMetadata(textureIndex_);
    textureLeftTop_ = { 0.0f, 0.0f };
    textureSize_ = { static_cast<float>(metadata.width), static_cast<float>(metadata.height) };
}

void Sprite::ClampTextureRect() {
    const auto& metadata = TextureManager::GetInstance()->GetMetadata(textureIndex_);
    const float width = static_cast<float>(metadata.width);
    const float height = static_cast<float>(metadata.height);
    // 残り幅・高さを最低1確保し、右端・下端が元画像からはみ出すのを防ぐ。
    textureLeftTop_.x = std::clamp(textureLeftTop_.x, 0.0f, width - 1.0f);
    textureLeftTop_.y = std::clamp(textureLeftTop_.y, 0.0f, height - 1.0f);
    textureSize_.x = std::clamp(textureSize_.x, 1.0f, width - textureLeftTop_.x);
    textureSize_.y = std::clamp(textureSize_.y, 1.0f, height - textureLeftTop_.y);
}

void Sprite::SetTextureLeftTop(const Vector2& leftTop) {
    // NaNや無限大はclampで正しく範囲補正できないため、代入前に拒否する。
    if (!std::isfinite(leftTop.x) || !std::isfinite(leftTop.y)) {
        throw std::invalid_argument("Texture crop origin must be finite");
    }
    textureLeftTop_ = leftTop;
    ClampTextureRect();
}

void Sprite::SetTextureSize(const Vector2& size) {
    // 幅・高さは有限値を前提とし、負値や画像外の有限値は後段で範囲内へ補正する。
    if (!std::isfinite(size.x) || !std::isfinite(size.y)) {
        throw std::invalid_argument("Texture crop size must be finite");
    }
    textureSize_ = size;
    ClampTextureRect();
}

void Sprite::SetColor(const Vector4& color) {
    // Map済みマテリアルへ直接反映するため、色変更専用のコピー処理は不要。
    assert(materialDataSprite_ != nullptr);
    materialDataSprite_->color = color;
}

void Sprite::Update() {
    DirectXCommon* dxCommon = spriteRenderer_->GetDirectXCommon();

    // 基準点をローカル原点へ移す。サイズは単位四角形のままで、後からスケールを掛ける。
    float left = -anchorPoint_.x;
    float right = 1.0f - anchorPoint_.x;
    float top = -anchorPoint_.y;
    float bottom = 1.0f - anchorPoint_.y;

    // ローカル原点（アンカー）から見た座標を反転し、その後で拡縮・回転・移動する。
    // 片軸の反転で面の表裏も逆になるため、SpriteRendererでは背面カリングを無効にする。
    if (isFlipX_) {
        left = -left;
        right = -right;
    }
    if (isFlipY_) {
        top = -top;
        bottom = -bottom;
    }
    vertexDataSprite_[0].position = { left, bottom, 0.0f, 1.0f }; // 左下
    vertexDataSprite_[1].position = { left, top, 0.0f, 1.0f }; // 左上
    vertexDataSprite_[2].position = { right, bottom, 0.0f, 1.0f }; // 右下
    vertexDataSprite_[3].position = { right, top, 0.0f, 1.0f }; // 右上

    // 元画像のピクセル座標をUVへ正規化する。反転は頂点位置で行うためUVの並びは共通。
    const auto& metadata = TextureManager::GetInstance()->GetMetadata(textureIndex_);
    const float textureWidth = static_cast<float>(metadata.width);
    const float textureHeight = static_cast<float>(metadata.height);
    const float texLeft = textureLeftTop_.x / textureWidth;
    const float texRight = (textureLeftTop_.x + textureSize_.x) / textureWidth;
    const float texTop = textureLeftTop_.y / textureHeight;
    const float texBottom = (textureLeftTop_.y + textureSize_.y) / textureHeight;
    vertexDataSprite_[0].texcoord = { texLeft, texBottom };
    vertexDataSprite_[1].texcoord = { texLeft, texTop };
    vertexDataSprite_[2].texcoord = { texRight, texBottom };
    vertexDataSprite_[3].texcoord = { texRight, texTop };

    // WVPMatrixを作って定数バッファに書き込む

    // 2Dの状態を行列生成用の3D Transformへ変換する。Z座標とX/Y回転は使わない。
    const Transform transformSprite{
        { size_.x, size_.y, 1.0f },
        { 0.0f, 0.0f, rotation_ },
        { position_.x, position_.y, 0.0f }
    };
    Matrix4x4 worldMatrixSprite = MatrixUtility::MakeAffineMatrix(transformSprite.scale, transformSprite.rotate, transformSprite.translate);

    // ビュー行列（2Dなので単位行列）
    Matrix4x4 viewMatrixSprite = MatrixUtility::MakeIdentity4x4();

    // クライアント領域の左上を(0,0)とする平行投影で、ピクセル座標を描画空間へ変換する。
    float clientWidth = float(dxCommon->GetWidth());
    float clientHeight = float(dxCommon->GetHeight());
    Matrix4x4 projectionMatrixSprite = MatrixUtility::MakeOrthographicMatrix(0.0f, 0.0f, clientWidth, clientHeight, 0.0f, 100.0f);

    // WVP行列を合成 (World * View * Projection)
    Matrix4x4 worldViewProjectionMatrixSprite = MatrixUtility::Multiply(worldMatrixSprite, MatrixUtility::Multiply(viewMatrixSprite, projectionMatrixSprite));

    // バッファに書き込む
    transformationMatrixDataSprite_->WVP = worldViewProjectionMatrixSprite;
    transformationMatrixDataSprite_->World = worldMatrixSprite;

    // パラメータからUVTransform用の行列を生成する
    Matrix4x4 uvTransformMatrix = MatrixUtility::MakeScaleMatrix(uvTransformSprite_.scale);
    uvTransformMatrix = MatrixUtility::Multiply(uvTransformMatrix, MatrixUtility::MakeRotateZMatrix(uvTransformSprite_.rotate.z));
    uvTransformMatrix = MatrixUtility::Multiply(uvTransformMatrix, MatrixUtility::MakeTranslateMatrix(uvTransformSprite_.translate));

    materialDataSprite_->uvTransform = uvTransformMatrix;
}

void Sprite::Draw() {
    // RootSignature・PSO・TopologyはSpriteRenderer::BeginDrawが設定済みであること。
    DirectXCommon* dxCommon = spriteRenderer_->GetDirectXCommon();
    // コマンドリストを取得
    ID3D12GraphicsCommandList* commandList = dxCommon->GetCommandList();

    // Spriteの描画（変更が必要なものだけ設定する）
    // 頂点バッファ(VBV)をSprite用のものに差し替え
    commandList->IASetVertexBuffers(0, 1, &vertexBufferViewSprite_);

    // インデックスバッファをセットするコマンド
    commandList->IASetIndexBuffer(&indexBufferViewSprite_);

    // マテリアルCBufferの場所を設定 (0番のRootParameter)
    commandList->SetGraphicsRootConstantBufferView(0, materialResourceSprite_->GetGPUVirtualAddress());

    // 1番のRootParameter（VertexShaderのWVP行列用）をSprite用のバッファに差し替え
    commandList->SetGraphicsRootConstantBufferView(1, transformationMatrixResourceSprite_->GetGPUVirtualAddress());

    // SRV番号へ依存せず、共有管理されたテクスチャのハンドルを参照する。
    commandList->SetGraphicsRootDescriptorTable(2,
        TextureManager::GetInstance()->GetSrvHandleGPU(textureIndex_));

    // インデックスを使う
    // (描画するインデックス数, インスタンス数, インデックスの開始位置, 頂点の開始位置, インスタンスの開始位置)
    commandList->DrawIndexedInstanced(6, 1, 0, 0, 0);
}

void Sprite::Finalize()
{
    // GPU完了待ちは呼び出し側の責務。借用している画像やRendererはここで解放しない。
    vertexResourceSprite_.Reset();
    indexResourceSprite_.Reset();
    transformationMatrixResourceSprite_.Reset();
    materialResourceSprite_.Reset();
    vertexDataSprite_ = nullptr;
    indexDataSprite_ = nullptr;
    transformationMatrixDataSprite_ = nullptr;
    materialDataSprite_ = nullptr;
    spriteRenderer_ = nullptr;
}

void Sprite::DrawImGui()
{
#ifdef USE_IMGUI
    ImGui::Begin("Settings");
    // 同じラベルの操作部品を複数Spriteで使っても、インスタンスごとに識別できる。
    ImGui::PushID(this);
    if (ImGui::CollapsingHeader("Sprite", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto* textures = TextureManager::GetInstance();
        const auto textureLabel = [](const std::string& path) {
            // 表示名はファイル名だけとし、登録キーの絶対パスは変更しない。
            return ConvertString(std::filesystem::path(ConvertString(path)).filename().wstring());
        };
        const std::string currentTexture = textureLabel(textures->GetTextureFilePath(textureIndex_));
        if (ImGui::BeginCombo("Texture", currentTexture.c_str())) {
            for (std::size_t i = 0; i < textures->GetTextureCount(); ++i) {
                const uint32_t index = static_cast<uint32_t>(i);
                const std::string& path = textures->GetTextureFilePath(index);
                const std::string label = textureLabel(path);
                const bool selected = textureIndex_ == index;
                ImGui::PushID(static_cast<int>(index));
                if (ImGui::Selectable(label.c_str(), selected)) { SetTexture(path); }
                if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", path.c_str()); }
                if (selected) { ImGui::SetItemDefaultFocus(); }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        // 切り取りはUVではなくピクセル単位で編集し、setterを通して画像内へ補正する。
        Vector2 cropOrigin = GetTextureLeftTop();
        if (ImGui::DragFloat2("Crop Origin (px)", &cropOrigin.x, 1.0f)) {
            SetTextureLeftTop(cropOrigin);
        }
        Vector2 cropSize = GetTextureSize();
        if (ImGui::DragFloat2("Crop Size (px)", &cropSize.x, 1.0f)) {
            SetTextureSize(cropSize);
        }
        if (ImGui::Button("Reset Crop")) { ResetTextureRect(); }
        // UIは一時コピーを編集し、公開setterを通してSpriteの状態を変更する。
        Vector2 position = GetPosition();
        if (ImGui::DragFloat2("Position (px)", &position.x, 1.0f)) {
            SetPosition(position);
        }
        float rotation = GetRotation();
        // ImGuiは度数で表示するが、受け渡すfloatはラジアンのまま。
        if (ImGui::SliderAngle("Rotation", &rotation, -180.0f, 180.0f)) {
            SetRotation(rotation);
        }
        Vector2 size = GetSize();
        if (ImGui::DragFloat2("Size (px)", &size.x, 1.0f, 1.0f, FLT_MAX,
            "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
            SetSize(size);
        }
        Vector2 anchorPoint = GetAnchorPoint();
        // 0～1には制限せず、資料のように負の値や1を超える位置も指定できる。
        if (ImGui::DragFloat2("Anchor Point", &anchorPoint.x, 0.01f, 0.0f, 0.0f, "%.2f")) {
            SetAnchorPoint(anchorPoint);
        }
        bool flipX = IsFlipX();
        if (ImGui::Checkbox("Flip Horizontal", &flipX)) {
            SetFlipX(flipX);
        }
        bool flipY = IsFlipY();
        if (ImGui::Checkbox("Flip Vertical", &flipY)) {
            SetFlipY(flipY);
        }
        if (ImGui::Button("Reset Transform")) {
            // 配置の編集項目だけを既定値へ戻す。画像・色・切り取り・UV変換は維持する。
            SetPosition({ 0.0f, 0.0f });
            SetRotation(0.0f);
            SetSize({ 640.0f, 360.0f });
            SetAnchorPoint({ 0.0f, 0.0f });
            SetFlipX(false);
            SetFlipY(false);
        }
        Vector4 color = GetColor();
        if (ImGui::ColorEdit4("Color (RGBA)", &color.x, ImGuiColorEditFlags_AlphaBar)) {
            SetColor(color);
        }
        // ここでは編集値だけを変え、UpdateでまとめてUV変換行列へ反映する。
        ImGui::DragFloat2("UV Translate", &uvTransformSprite_.translate.x, 0.01f, -10.0f, 10.0f);
        ImGui::DragFloat2("UV Scale", &uvTransformSprite_.scale.x, 0.01f, -10.0f, 10.0f);
        ImGui::SliderAngle("UV Rotate", &uvTransformSprite_.rotate.z);
    }
    ImGui::PopID();
    ImGui::End();
#endif
}

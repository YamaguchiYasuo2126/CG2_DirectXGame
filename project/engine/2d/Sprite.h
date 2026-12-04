#pragma once

#include <Windows.h>
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>
#include <string>

#include "Matrix4x4.h"
#include "Vector2.h"
#include "Vector4.h"
#include "Transform.h"
#include "VertexData.h"
#include "Material.h"
#include "TransformationMatrix.h"

// 共有描画設定はポインタとして参照するため、ここでは前方宣言だけでよい。
class SpriteRenderer;

// 2Dスプライトの初期化、更新、描画を担当
class Sprite {
public:
    // 指定画像はTextureManagerで読み込み済みであること。初期化時に番号を保存する。
    void Initialize(SpriteRenderer* spriteRenderer, const std::string& textureFilePath);

    // 更新処理（行列の再計算など）
    void Update();

    // 頂点・インデックス・定数バッファを設定する。直前にSpriteRenderer::BeginDrawが必要。
    void Draw();

    void DrawImGui();

    // Map先への参照を解除し、スプライトが所有するバッファを解放する。
    void Finalize();

    // 画面左上を原点とするアンカーポイントの座標（ピクセル）。Updateで行列へ反映する。
    const Vector2& GetPosition() const { return position_; }
    void SetPosition(const Vector2& position) { position_ = position; }

    // アンカーポイントを中心としたZ軸回転。APIの単位はラジアン。
    float GetRotation() const { return rotation_; }
    void SetRotation(float rotation) { rotation_ = rotation; }

    // 回転前の表示幅・高さ（ピクセル）。単位四角形のスケールとしてUpdateで反映する。
    const Vector2& GetSize() const { return size_; }
    void SetSize(const Vector2& size) { size_ = size; }

    // 画像内の相対位置。(0,0)は左上、(0.5,0.5)は中央、(1,1)は右下。
    // 範囲外も許可し、画像外を回転・拡縮の基準点にできる。UVの切り出しには影響しない。
    const Vector2& GetAnchorPoint() const { return anchorPoint_; }
    void SetAnchorPoint(const Vector2& anchorPoint) { anchorPoint_ = anchorPoint; }

    // アンカーポイントを基準にローカル頂点を反転する。UVやサイズの値は変更しない。
    bool IsFlipX() const { return isFlipX_; }
    void SetFlipX(bool isFlipX) { isFlipX_ = isFlipX; }
    bool IsFlipY() const { return isFlipY_; }
    void SetFlipY(bool isFlipY) { isFlipY_ = isFlipY; }

    // Initialize後、Finalize前に使用する。RGBAをMap済みマテリアルへ直接読み書きする。
    // テクスチャに乗算する色。白は元の色、alphaは0で透明・1で不透明。
    const Vector4& GetColor() const;
    void SetColor(const Vector4& color);

    // 読み込み済み画像へ切り替え、切り取り範囲は画像全体へ戻す。表示サイズ等は維持する。
    void SetTexture(const std::string& textureFilePath);
    uint32_t GetTextureIndex() const { return textureIndex_; }

    // 元画像内の切り取り左上座標と幅・高さ（ピクセル）。テクスチャ指定後に使用する。
    // 範囲は画像内へ補正し、切り取り幅・高さは最低1ピクセルとする。
    const Vector2& GetTextureLeftTop() const { return textureLeftTop_; }
    void SetTextureLeftTop(const Vector2& leftTop);
    const Vector2& GetTextureSize() const { return textureSize_; }
    void SetTextureSize(const Vector2& size);
    void ResetTextureRect() { AdjustTextureSize(); }

private:
    // 画像メタデータから切り取り範囲を画像全体へ合わせる。
    void AdjustTextureSize();
    void ClampTextureRect();
    // 共有設定は借用。Spriteより先に初期化し、Spriteの終了後に破棄する。
    SpriteRenderer* spriteRenderer_ = nullptr;
    uint32_t textureIndex_ = 0; // TextureManager内の要素番号。描画時のパス検索を省く。
    Vector2 textureLeftTop_{ 0.0f, 0.0f };
    Vector2 textureSize_{ 1.0f, 1.0f }; // 初期化時に実際の画像サイズへ置き換える。

    // Sprite用のマテリアルリソースとデータポインタ
    Microsoft::WRL::ComPtr<ID3D12Resource> materialResourceSprite_;
    Material* materialDataSprite_ = nullptr;

    // --- リソース関連 ---
    // Sprite用の頂点リソース（三角形2枚分）
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResourceSprite_;
    // 頂点バッファビュー
    D3D12_VERTEX_BUFFER_VIEW vertexBufferViewSprite_{};
    // 頂点データ書き込み用ポインタ（Map用）
    VertexData* vertexDataSprite_ = nullptr;

    // インデックスバッファ用の変数
    Microsoft::WRL::ComPtr<ID3D12Resource> indexResourceSprite_;
    D3D12_INDEX_BUFFER_VIEW indexBufferViewSprite_{};
    uint32_t* indexDataSprite_ = nullptr;

    // Sprite用のTransformationMatrix（WVP行列）リソース
    Microsoft::WRL::ComPtr<ID3D12Resource> transformationMatrixResourceSprite_;
    // 行列データ書き込み用ポインタ（Map用）
    TransformationMatrix* transformationMatrixDataSprite_ = nullptr;

    // Sprite自身が状態を所有する。呼び出し側に座標や角度の永続的な複製は不要。
    Vector2 position_{ 0.0f, 0.0f };
    float rotation_ = 0.0f;
    Vector2 size_{ 640.0f, 360.0f };
    Vector2 anchorPoint_{ 0.0f, 0.0f };
    bool isFlipX_ = false; // 左右反転。
    bool isFlipY_ = false; // 上下反転。左右反転と同時に指定できる。

    // UVTransform用の変数
    Transform uvTransformSprite_
    {
        {1.0f, 1.0f, 1.0f},
        {0.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 0.0f}
    };
};

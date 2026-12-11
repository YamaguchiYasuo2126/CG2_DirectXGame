#include "ModelCommon.h"
#include <cassert>

void ModelCommon::Initialize(DirectXCommon* dxCommon) {
	// デバイスをもう一つ生成するのではなく、アプリ全体で使う描画基盤を共有する。
	assert(dxCommon != nullptr);
	dxCommon_ = dxCommon;
}

void ModelCommon::Finalize() {
	// DirectXCommonの所有者はGameApplication。ここでは借用ポインタを無効化するだけでよい。
	dxCommon_ = nullptr;
}

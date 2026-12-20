// ウィンドウ操作をせず、非表示の描画先でSRVの再利用・GPU待機・利用側の終了を検証する。
#include <Windows.h>
#include <d3d12sdklayers.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "DirectXCommon.h"
#include "DirectXResource.h"
#include "Logger.h"
#include "ModelManager.h"
#include "Object3d.h"
#include "Object3dRenderer.h"
#include "Particle.h"
#include "ShaderCompiler.h"
#include "SrvDescriptorManager.h"
#include "TextureManager.h"
#include "WeatherSystem.h"

namespace {
void Check(bool condition, const char* message) {
	if (!condition) { throw std::runtime_error(message); }
}
template<class Exception, class Action> void ExpectThrow(Action action) {
	bool caught = false;
	try { action(); } catch (const Exception&) { caught = true; }
	Check(caught, "Expected exception was not thrown");
}

int RunTests() {
	Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM initialization failed");
	const HINSTANCE module = GetModuleHandle(nullptr);
	WNDCLASS wc{};
	wc.lpfnWndProc = DefWindowProc;
	wc.hInstance = module;
	wc.lpszClassName = L"SrvDescriptorManagerTests";
	Check(RegisterClass(&wc) != 0, "Window class registration failed");
	const HWND hwnd = CreateWindow(wc.lpszClassName, L"SRV tests", WS_OVERLAPPEDWINDOW,
		0, 0, 640, 480, nullptr, nullptr, module, nullptr);
	Check(hwnd != nullptr, "Hidden window creation failed");

	Logger logger;
	logger.Initialize();
	DirectXCommon dx;
	dx.Initialize(hwnd, 640, 480, &logger);
	Microsoft::WRL::ComPtr<ID3D12InfoQueue> messages;
	Check(SUCCEEDED(dx.GetDevice()->QueryInterface(IID_PPV_ARGS(&messages))), "Debug info queue is unavailable");
	for (const auto severity : { D3D12_MESSAGE_SEVERITY_CORRUPTION, D3D12_MESSAGE_SEVERITY_ERROR,
		D3D12_MESSAGE_SEVERITY_WARNING }) {
		messages->SetBreakOnSeverity(severity, false);
	}

	SrvDescriptorManager descriptors;
	ExpectThrow<std::logic_error>([&] { descriptors.Allocate(); });
	ExpectThrow<std::invalid_argument>([&] { descriptors.Initialize(&dx, 0); });
	descriptors.Initialize(&dx, 4);
	ExpectThrow<std::logic_error>([&] { descriptors.Initialize(&dx); });
	ExpectThrow<std::logic_error>([&] { descriptors.BindHeap(); });
	uint32_t slots[4]{};
	for (uint32_t i = 0; i < 4; ++i) {
		slots[i] = descriptors.Allocate();
		Check(slots[i] == i, "Initial allocation order or slot zero is wrong");
	}
	Check(!descriptors.CanAllocate(), "Full heap still reports free space");
	ExpectThrow<std::runtime_error>([&] { descriptors.Allocate(); });
	ExpectThrow<std::out_of_range>([&] { descriptors.Free(4); });
	Check(descriptors.GetIndexFromHandles(descriptors.GetCpuHandle(0), descriptors.GetGpuHandle(0)) == 0,
		"Handle round trip failed");
	ExpectThrow<std::invalid_argument>([&] {
		descriptors.GetIndexFromHandles(descriptors.GetCpuHandle(0), descriptors.GetGpuHandle(1));
	});
	auto misaligned = descriptors.GetCpuHandle(0);
	++misaligned.ptr;
	ExpectThrow<std::invalid_argument>([&] {
		descriptors.GetIndexFromHandles(misaligned, descriptors.GetGpuHandle(0));
	});
	descriptors.Free(slots[1]);
	ExpectThrow<std::logic_error>([&] { descriptors.Free(slots[1]); });
	slots[1] = descriptors.Allocate();
	Check(slots[1] == 1, "Completed descriptor was not reused");
	ExpectThrow<std::logic_error>([&] { descriptors.Finalize(); });

	dx.BeginFrame();
	descriptors.BindHeap();
	descriptors.Free(slots[0]);
	Check(descriptors.GetPendingCount() == 1, "Recorded frame did not defer Free");
	ExpectThrow<std::logic_error>([&] { descriptors.Free(slots[0]); });
	ExpectThrow<std::logic_error>([&] { descriptors.GetGpuHandle(slots[0]); });
	ExpectThrow<std::logic_error>([&] { dx.WaitForGpuIdle(); });
	Check(!descriptors.CanAllocate(), "Descriptor was reused before frame submission");
	dx.EndFrame();
	slots[0] = descriptors.Allocate();
	Check(slots[0] == 0, "Descriptor was not reclaimed after frame completion");

	dx.BeginResourceUpload();
	descriptors.Free(slots[2]);
	Check(!descriptors.CanAllocate(), "Descriptor was reused before upload submission");
	dx.ExecuteResourceUpload();
	slots[2] = descriptors.Allocate();
	Check(slots[2] == 2, "Descriptor was not reclaimed after upload completion");

	auto buffer = DirectXResource::CreateBufferResource(dx.GetDevice(), 64);
	descriptors.CreateStructuredBufferSrv(slots[0], buffer.Get(), 4, 16);
	ExpectThrow<std::invalid_argument>([&] {
		descriptors.CreateStructuredBufferSrv(slots[0], buffer.Get(), 8, 16);
	});
	ExpectThrow<std::invalid_argument>([&] {
		descriptors.CreateStructuredBufferSrv(slots[0], buffer.Get(), 1, 3);
	});
	auto oversized = DirectXResource::CreateBufferResource(dx.GetDevice(), 4096);
	ExpectThrow<std::invalid_argument>([&] {
		descriptors.CreateStructuredBufferSrv(slots[0], oversized.Get(), 1, 4096);
	});
	auto image = DirectXResource::LoadTexture("resources/uvChecker.png");
	auto texture = DirectXResource::CreateTextureResource(dx.GetDevice(), image.GetMetadata());
	DirectXResource::UploadTextureData(texture.Get(), image);
	descriptors.CreateTexture2DSrv(slots[1], texture.Get(), image.GetMetadata().format,
		static_cast<UINT>(image.GetMetadata().mipLevels));
	ExpectThrow<std::invalid_argument>([&] {
		descriptors.CreateTexture2DSrv(slots[1], texture.Get(), DXGI_FORMAT_UNKNOWN, 1);
	});
	for (uint32_t slot : slots) { descriptors.Free(slot); }
	Check(descriptors.GetFreeCount() == 4 && descriptors.GetPendingCount() == 0, "Descriptor accounting is wrong");
	descriptors.Finalize();
	descriptors.Finalize();

	// 実際の利用者を同じヒープへ接続し、共有画像とStructuredBufferの描画を検証する。
	descriptors.Initialize(&dx);
	auto* textures = TextureManager::GetInstance();
	textures->Initialize(&dx, &descriptors);
	auto* models = ModelManager::GetInstance();
	models->Initialize(&dx);
	ShaderCompiler compiler;
	compiler.Initialize(&logger);
	Object3dRenderer renderer;
	renderer.Initialize(&dx, &compiler, &logger);
	dx.BeginResourceUpload();
	textures->LoadTexture("resources/uvChecker.png");
	const uint32_t textureIndex = textures->GetTextureIndexByFilePath("resources/uvChecker.png");
	const uint32_t count = descriptors.GetAllocatedCount();
	textures->LoadTexture("resources/./uvChecker.png");
	Check(count == descriptors.GetAllocatedCount(), "Duplicate texture allocated an extra SRV");
	models->LoadModel("resources/plane.obj");
	Check(textureIndex == textures->GetTextureIndexByFilePath("resources/uvChecker.png"), "Texture index changed");
	Particle particle;
	particle.Initialize(&dx, &descriptors, &compiler, &logger);
	WeatherSystem weather;
	weather.Initialize(&dx, &descriptors, &compiler);
	dx.ExecuteResourceUpload();
	textures->ReleaseIntermediateResources();

	Object3d first, second;
	first.Initialize(&renderer, "First", false);
	second.Initialize(&renderer, "Second", false);
	first.SetModel("resources/plane.obj");
	second.SetModel("resources/plane.obj");
	Check(first.GetModel() == second.GetModel(), "Shared model identity was lost");
	first.SetTranslate({ -0.5f, 0.0f, 0.5f });
	second.SetTranslate({ 0.5f, 0.0f, 0.5f });
	particle.EmitBurst({ 0.0f, 0.0f, 0.5f }, 8);
	for (int frame = 0; frame < 3; ++frame) {
		first.Update();
		second.Update();
		models->Update();
		particle.Update(1.0f / 60.0f);
		weather.Update(1.0f / 60.0f, {}, MatrixUtility::MakeIdentity4x4(), MatrixUtility::MakeIdentity4x4());
		dx.BeginFrame();
		descriptors.BindHeap();
		renderer.BeginDraw(false);
		first.Draw();
		second.Draw();
		particle.Draw();
		weather.Draw();
		dx.EndFrame();
	}
	first.Finalize();
	second.Finalize();
	particle.Finalize();
	weather.Finalize();
	models->Finalize();
	TextureManager::Finalize();
	Check(descriptors.GetAllocatedCount() == 0, "A consumer leaked an SRV");
	descriptors.Finalize();
	renderer.Finalize();
	compiler.Finalize();
	texture.Reset();
	buffer.Reset();
	oversized.Reset();

	for (UINT64 i = 0; i < messages->GetNumStoredMessagesAllowedByRetrievalFilter(); ++i) {
		SIZE_T size = 0;
		messages->GetMessage(i, nullptr, &size);
		std::vector<char> bytes(size);
		auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
		messages->GetMessage(i, message, &size);
		if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) {
			throw std::runtime_error(message->pDescription);
		}
	}
	messages.Reset();
	dx.Finalize();
	logger.Finalize();
	DestroyWindow(hwnd);
	UnregisterClass(wc.lpszClassName, module);
	CoUninitialize();
	std::cout << "PASS: SRV exhaustion, reuse, double-free, handles, frame/upload retirement, consumers, zero leaks\n";
	return 0;
}
}

int main() {
	try { return RunTests(); }
	catch (const std::exception& error) {
		std::cerr << "FAIL: " << error.what() << '\n';
		return 1;
	}
}

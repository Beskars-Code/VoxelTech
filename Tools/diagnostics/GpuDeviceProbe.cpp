#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cwchar>

using Microsoft::WRL::ComPtr;

static void PrintResult(const wchar_t* Step, HRESULT Result)
{
    std::wprintf(L"%ls: HRESULT=0x%08lX\n", Step, static_cast<unsigned long>(Result));
}

static HRESULT CreateQueue(ID3D12Device* Device, D3D12_COMMAND_LIST_TYPE Type, const wchar_t* Name)
{
    D3D12_COMMAND_QUEUE_DESC Description{};
    Description.Type = Type;
    Description.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    Description.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    Description.NodeMask = 0;
    ComPtr<ID3D12CommandQueue> Queue;
    const HRESULT Result = Device->CreateCommandQueue(&Description, IID_PPV_ARGS(&Queue));
    PrintResult(Name, Result);
    Queue.Reset();
    std::wprintf(L"  Queue reference released\n");
    return Result;
}

static HRESULT ProbeQueues(ID3D12Device* Device)
{
    const struct { D3D12_COMMAND_LIST_TYPE Type; const wchar_t* Name; } Kinds[] = {
        {D3D12_COMMAND_LIST_TYPE_DIRECT, L"CreateCommandQueue DIRECT NORMAL flags=NONE node=0"},
        {D3D12_COMMAND_LIST_TYPE_COMPUTE, L"CreateCommandQueue COMPUTE NORMAL flags=NONE node=0"},
        {D3D12_COMMAND_LIST_TYPE_COPY, L"CreateCommandQueue COPY NORMAL flags=NONE node=0"},
    };
    for (const auto& Kind : Kinds)
    {
        const HRESULT Result = CreateQueue(Device, Kind.Type, Kind.Name);
        if (FAILED(Result)) { return Result; }
    }
    return S_OK;
}

static HRESULT ProbeAdapter(IDXGIAdapter1* Adapter, UINT& HardwareCount)
{
    DXGI_ADAPTER_DESC1 Description{};
    HRESULT Result = Adapter->GetDesc1(&Description);
    PrintResult(L"GetDesc1", Result);
    if (FAILED(Result)) { return Result; }
    if (Description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
    {
        std::wprintf(L"Skipping software adapter: %ls\n", Description.Description);
        return S_OK;
    }
    ++HardwareCount;
    std::wprintf(L"Adapter: %ls vendor=0x%04X device=0x%04X dedicated=%llu MiB\n",
        Description.Description, Description.VendorId, Description.DeviceId,
        static_cast<unsigned long long>(Description.DedicatedVideoMemory / (1024 * 1024)));
    ComPtr<ID3D12Device> Device;
    Result = D3D12CreateDevice(Adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&Device));
    PrintResult(L"D3D12CreateDevice FL11_0", Result);
    if (FAILED(Result)) { return Result; }
    Result = ProbeQueues(Device.Get());
    Device.Reset();
    std::wprintf(L"Device reference released\n");
    return Result;
}

static int ProbeAdapters(IDXGIFactory1* Factory)
{
    UINT HardwareCount = 0;
    for (UINT Index = 0; ; ++Index)
    {
        ComPtr<IDXGIAdapter1> Adapter;
        const HRESULT Result = Factory->EnumAdapters1(Index, &Adapter);
        if (Result == DXGI_ERROR_NOT_FOUND) { break; }
        PrintResult(L"EnumAdapters1", Result);
        if (FAILED(Result)) { return 1; }
        if (FAILED(ProbeAdapter(Adapter.Get(), HardwareCount))) { return 1; }
    }
    std::wprintf(L"Hardware adapters checked: %u\n", HardwareCount);
    if (HardwareCount == 0) { return 1; }
    return 0;
}

int wmain()
{
    ComPtr<IDXGIFactory1> Factory;
    const HRESULT Result = CreateDXGIFactory1(IID_PPV_ARGS(&Factory));
    PrintResult(L"CreateDXGIFactory1", Result);
    if (FAILED(Result)) { return 1; }
    const int ExitCode = ProbeAdapters(Factory.Get());
    Factory.Reset();
    std::wprintf(L"All queue, device, adapter and factory references released; exit=%d\n", ExitCode);
    return ExitCode;
}

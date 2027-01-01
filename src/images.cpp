#include "images.hpp"

#include "files.hpp"
#include "log.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wincodec.h>

#include <unordered_map>
#include <vector>

constexpr UINT MAX_SIDE = 8192;
constexpr UINT BYTES_PER_PIXEL = 4;

static ID3D11Device* device = nullptr;
static std::unordered_map<std::string, Image> images;

static bool read_pixels(const std::string& path, std::vector<BYTE>& pixels, UINT& width,
                        UINT& height);
static bool make_texture(const std::vector<BYTE>& pixels, UINT width, UINT height, Image& image);

void images_set_device(void* new_device)
{
    images_clear();
    device = (ID3D11Device*)new_device;
}

const Image& images_get(const std::string& path)
{
    std::string key = files_key(path);
    auto found = images.find(key);
    if (found != images.end())
    {
        return found->second;
    }
    Image image;
    std::vector<BYTE> pixels;
    UINT width = 0;
    UINT height = 0;
    bool is_network = key.substr(0, 2) == "\\\\" ||
                      GetDriveTypeW(files_to_wide(path.substr(0, 3)).c_str()) == DRIVE_REMOTE;
    bool is_shown = !is_network && device != nullptr && read_pixels(path, pixels, width, height) &&
                    make_texture(pixels, width, height, image);
    if (!is_shown)
    {
        log_info("no picture from %s", path.c_str());
    }
    return images.insert({ key, image }).first->second;
}

void images_clear()
{
    for (auto& entry : images)
    {
        if (entry.second.texture != ImTextureID_Invalid)
        {
            ((ID3D11ShaderResourceView*)(intptr_t)entry.second.texture)->Release();
        }
    }
    images.clear();
}

static bool read_pixels(const std::string& path, std::vector<BYTE>& pixels, UINT& width,
                        UINT& height)
{
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr))
    {
        hr = factory->CreateDecoderFromFilename(files_to_wide(path).c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnDemand, &decoder);
    }
    if (SUCCEEDED(hr))
    {
        hr = decoder->GetFrame(0, &frame);
    }
    if (SUCCEEDED(hr))
    {
        hr = frame->GetSize(&width, &height);
    }
    if (SUCCEEDED(hr) && (width == 0 || height == 0 || width > MAX_SIDE || height > MAX_SIDE))
    {
        hr = E_INVALIDARG;
    }
    if (SUCCEEDED(hr))
    {
        hr = factory->CreateFormatConverter(&converter);
    }
    if (SUCCEEDED(hr))
    {
        hr = converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                   nullptr, 0.0, WICBitmapPaletteTypeCustom);
    }
    if (SUCCEEDED(hr))
    {
        pixels.resize((size_t)width * height * BYTES_PER_PIXEL);
        hr = converter->CopyPixels(nullptr, width * BYTES_PER_PIXEL, (UINT)pixels.size(),
                                   pixels.data());
    }
    IUnknown* objects[] = { converter, frame, decoder, factory };
    for (IUnknown* object : objects)
    {
        if (object != nullptr)
        {
            object->Release();
        }
    }
    return SUCCEEDED(hr);
}

// With smaller copies, so that it stays sharp when drawn small.
static bool make_texture(const std::vector<BYTE>& pixels, UINT width, UINT height, Image& image)
{
    D3D11_TEXTURE2D_DESC description = {};
    description.Width = width;
    description.Height = height;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    description.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &texture)))
    {
        return false;
    }
    ID3D11ShaderResourceView* view = nullptr;
    HRESULT hr = device->CreateShaderResourceView(texture, nullptr, &view);
    if (SUCCEEDED(hr))
    {
        ID3D11DeviceContext* context = nullptr;
        device->GetImmediateContext(&context);
        context->UpdateSubresource(texture, 0, nullptr, pixels.data(), width * BYTES_PER_PIXEL, 0);
        context->GenerateMips(view);
        context->Release();
        image.texture = (ImTextureID)(intptr_t)view;
        image.width = (int)width;
        image.height = (int)height;
    }
    texture->Release();
    return SUCCEEDED(hr);
}

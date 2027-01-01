#pragma once

#include "imgui.h"

#include <string>

// Pictures for the markdown preview, read by Windows (PNG, JPG, BMP, GIF and what else it knows).

struct Image
{
    ImTextureID texture = ImTextureID_Invalid; // invalid: it can't be shown
    int width = 0;
    int height = 0;
};

// The device (an ID3D11Device) to make textures with. Pictures of the one before are dropped.
void images_set_device(void* device);

// A picture from a file, read the first time it is asked for. Files on the network aren't read:
// looking at a document must not reach out to other computers.
const Image& images_get(const std::string& path);

// Forget all pictures.
void images_clear();

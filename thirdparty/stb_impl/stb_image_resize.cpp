#define STB_IMAGE_RESIZE_IMPLEMENTATION
#define STB_IMAGE_RESIZE_STATIC
#include "deprecated/stb_image_resize.h"

float stbir_srgb_to_linear_float(const float value)
{
    return stbir__srgb_to_linear(value);
}

float stbir_linear_to_srgb_float(const float value)
{
    return stbir__linear_to_srgb(value);
}

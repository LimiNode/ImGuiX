#pragma once
#ifndef _IMGUIX_EXTENSIONS_EXTENSIONS_HPP_INCLUDED
#define _IMGUIX_EXTENSIONS_EXTENSIONS_HPP_INCLUDED

/// \file extensions.hpp
/// \brief Unified include for all ImGuiX extensions.
/// \note Includes style patches, scoped overrides, and rendering helpers.

#include "extensions/ema.hpp"
#include "extensions/force_opaque_style.hpp"
#include "extensions/scoped_style.hpp"

#ifdef IMGUIX_ENABLE_MEDIA
#include "extensions/media/image_views.hpp"
#ifdef IMGUIX_ENABLE_IMGUI_MD
#include "extensions/media/markdown_images.hpp"
#endif
#endif

#endif // _IMGUIX_EXTENSIONS_EXTENSIONS_HPP_INCLUDED

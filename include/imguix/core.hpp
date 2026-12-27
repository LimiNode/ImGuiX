#pragma once
#ifndef _IMGUIX_CORE_HPP_INCLUDED
#define _IMGUIX_CORE_HPP_INCLUDED

/// \file core.hpp
/// \brief Primary include file aggregating core ImGuiX components.
/// 
/// Includes the main interfaces and modules for application control,
/// window and event systems, controller-model interaction, and resource management.

#if defined(IMGUIX_USE_SFML_BACKEND)
#include <SFML/Graphics.hpp>
#include <SFML/Window.hpp>
#include <imgui-SFML.h>
#elif defined(IMGUIX_USE_GLFW_BACKEND)
#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#elif defined(IMGUIX_USE_SDL2_BACKEND)
#include <SDL.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_opengl3.h>
#else
// No backend specified
#endif

#ifdef IMGUI_ENABLE_FREETYPE
#include <imgui_freetype.h>
#endif

#ifdef IMGUIX_ENABLE_IMPLOT
#include <implot.h>
#endif

#ifdef IMGUIX_ENABLE_IMPLOT3D
#include <implot3d.h>
#endif

#include <imgui.h>

// --- Event and PubSub system ---
#include "core/pubsub.hpp"                         ///< EventBus, Event, EventMediator
#include "core/events.hpp"                         ///< Common built-in events

// --- Locale and Fonts ---
#include "core/i18n.hpp"                           ///< Localization utilities
#include "core/fonts/FontManager.hpp"              ///< FontManager: centralized font loading (ImGui atlas + FreeType)

// --- Options Store ---
#include "core/options/OptionsStore.hpp"           ///< JSON-backed options store

// --- Resource system ---
#include "core/resource/ResourceRegistry.hpp"      ///< Global registry for shared resources

// --- Theme system ---
#include "core/themes/ThemeManager.hpp"            ///< Theme manager for ImGui styles
#include "core/themes/theme_value_utils.hpp"       ///< Typed helpers for custom theme values

// --- Notification system ---
#include "core/notify/NotificationManager.hpp"     ///< Toast notification manager

// --- Optional media cache ---
#include "core/media/media_cache.hpp"               ///< Scoped asynchronous media cache

// --- Controller and model interfaces ---
#include "core/application/ApplicationContext.hpp" ///< Interface for application access
#include "core/window/WindowInterface.hpp"         ///< Interface for window control
#include "core/model/FeatureAccess.hpp"            ///< Controller feature model access
#include "core/controller/Controller.hpp"          ///< Base interface for controllers
#include "core/model/Model.hpp"                    ///< Base interface for models
#include "core/model/FeatureModel.hpp"             ///< Base class for feature models

// --- Windowing system ---
#include "core/window/WindowInstance.hpp"          ///< Abstract window interface
#include "core/window/WindowManager.hpp"           ///< Window management

// --- Application infrastructure ---
#include "core/application/Application.hpp"        ///< Main application class

#endif // _IMGUIX_CORE_HPP_INCLUDED

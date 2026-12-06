#pragma once

#include <filesystem>
#include <string>

#include "asset/AssetManager.hpp"
#include "entity/ComponentRegistry.hpp"
#include "scene/IScene.hpp"

namespace Atlas {
    class Renderer;
    struct ProjectManifest;

#ifndef ATLAS_PROJECT_API
#if defined(ATLAS_PLATFORM_WINDOWS)
#define ATLAS_PROJECT_API __declspec(dllexport)
#else
#define ATLAS_PROJECT_API __attribute__((visibility("default")))
#endif
#endif

#define ATLAS_PROJECT(x) \
extern "C" ATLAS_PROJECT_API Atlas::IProjectModule* atlasCreateProjectModule() { \
return new x(); \
} \
\
extern "C" ATLAS_PROJECT_API void atlasDestroyProjectModule(Atlas::IProjectModule* module) { \
delete module; \
}


    struct ProjectContext {
        Renderer &renderer;
        AssetManager &assets;
        ComponentRegistry &components;
        const ProjectManifest &manifest;
        std::filesystem::path projectRoot;
        std::filesystem::path assetRoot;
    };

    class IProjectModule {
    public:
        virtual ~IProjectModule() = default;

        /// Called before onProjectLoaded, inside a registration scope owned by this module.
        /// Register game-defined components here; the engine drops them again on unload.
        virtual void onRegisterComponents(ComponentRegistry &registry) {
        }

        virtual void onProjectLoaded(ProjectContext &context) {
        }

        virtual IScene *createScene(ProjectContext &context, const std::string &sceneId) = 0;
        virtual void destroyScene(IScene *scene) { delete scene; }

        virtual void onProjectUnloaded(ProjectContext &context) {
        }
    };

    using CreateProjectModuleFn = IProjectModule *(*)();
    using DestroyProjectModuleFn = void (*)(IProjectModule *);

    inline constexpr const char *CREATE_PROJECT_MODULE_SYMBOL = "atlasCreateProjectModule";
    inline constexpr const char *DESTROY_PROJECT_MODULE_SYMBOL = "atlasDestroyProjectModule";
}

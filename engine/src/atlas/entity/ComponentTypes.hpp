#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entity/entity.hpp>
#include <entt/entity/registry.hpp>
#include <nlohmann/json.hpp>

#include "core/Core.hpp"

namespace Atlas {
    class AssetManager;

    namespace ComponentFlags {
        enum : uint32_t {
            None = 0,
            Transient = BIT(0),       // never written to disk
            HideInInspector = BIT(1), // not offered in UI / ent_* commands
            GameDefined = BIT(2),     // registered by a game module, not the engine
            SingleInstance = BIT(3),  // at most one per level (skybox, post-process volume)
        };
    }

    namespace FieldFlags {
        enum : uint32_t {
            None = 0,
            ReadOnly = BIT(0),
            Hidden = BIT(1),
            Transient = BIT(2), // skipped by serialization, still inspectable
            Color = BIT(3),     // vec3/vec4 is a color, not a direction
            Radians = BIT(4),   // show as degrees, store as radians
            AssetRef = BIT(5),  // field is an AssetHandle
        };
    }

    /// Everything a field may need in order to resolve itself. Supplied by the caller
    /// (level serializer, save system, console, inspector), not by the registry.
    struct FieldContext {
        AssetManager *assets = nullptr;
        std::filesystem::path projectRoot;
        std::filesystem::path assetRoot;

        /// Hook for turning a serialized asset path into a virtual path the AssetManager
        /// understands. Identity when unset.
        std::function<std::string(const std::string &)> resolveAssetPath;

        /// Entity references are opaque to the registry: the owner of the entity id scheme
        /// supplies the mapping both ways. Raw uint32 when unset.
        std::function<nlohmann::json(entt::entity)> writeEntity;
        std::function<entt::entity(const nlohmann::json &)> readEntity;
    };

    struct FieldInfo {
        std::string name;    // stable key on disk
        std::string display; // label for UI
        std::string typeName;
        uint32_t typeHash = 0;
        uint32_t flags = FieldFlags::None;

        // Inspector hints; all zero means "no clamp, pick a default speed".
        float min = 0.0f;
        float max = 0.0f;
        float speed = 0.0f;

        std::function<void(const void *, nlohmann::json &, const FieldContext &)> toJson;
        std::function<void(void *, const nlohmann::json &, const FieldContext &)> fromJson;
        std::function<void *(void *)> address;
    };

    /// Type-erased description of one component type, built-in or game-defined.
    struct ATLAS_API ComponentType {
        std::string name; // stable key on disk, e.g. "Transform"
        std::string display;
        uint32_t id = 0;    // entt::type_hash, stable across DLLs for one toolchain
        uint32_t owner = 0; // registration scope; 0 = engine
        uint32_t flags = ComponentFlags::None;
        size_t size = 0;
        std::vector<FieldInfo> fields;

        // entt operations, erased so runtime-named code paths can use them.
        std::function<void *(entt::registry &, entt::entity)> emplace;
        std::function<void *(entt::registry &, entt::entity)> tryGet;
        std::function<const void *(const entt::registry &, entt::entity)> tryGetConst;
        std::function<bool(const entt::registry &, entt::entity)> has;
        std::function<void(entt::registry &, entt::entity)> remove;
        std::function<void(entt::registry &, entt::entity, const void *)> copyTo;
        std::function<void(entt::registry &, const std::function<void(entt::entity, void *)> &)> each;

        bool serializable() const { return (flags & ComponentFlags::Transient) == 0; }

        const FieldInfo *findField(std::string_view fieldName) const;

        /// Writes every non-transient field into `out` as an object.
        void serialize(const void *component, nlohmann::json &out, const FieldContext &context) const;

        /// Reads the fields present in `in`; absent fields keep their constructed defaults.
        void deserialize(void *component, const nlohmann::json &in, const FieldContext &context) const;
    };
}

#include "entity/ComponentRegistry.hpp"

#include <algorithm>

#include "core/Log.hpp"
#include "entity/Components.hpp"

namespace Atlas {
    const FieldInfo *ComponentType::findField(std::string_view fieldName) const {
        const auto it = std::ranges::find_if(fields, [&](const FieldInfo &info) {
            return info.name == fieldName;
        });
        return it == fields.end() ? nullptr : &*it;
    }

    void ComponentType::serialize(const void *component, nlohmann::json &out, const FieldContext &context) const {
        out = nlohmann::json::object();

        if (!component) {
            return; // tag component: presence of the key is the whole payload
        }

        for (const FieldInfo &info: fields) {
            if (info.flags & FieldFlags::Transient) {
                continue;
            }

            nlohmann::json value;
            info.toJson(component, value, context);
            out[info.name] = std::move(value);
        }
    }

    void ComponentType::deserialize(void *component, const nlohmann::json &in, const FieldContext &context) const {
        if (!component || !in.is_object()) {
            return;
        }

        for (const FieldInfo &info: fields) {
            if (info.flags & FieldFlags::Transient) {
                continue;
            }

            const auto it = in.find(info.name);
            if (it == in.end() || it->is_null()) {
                continue; // absent field keeps its default
            }

            try {
                info.fromJson(component, *it, context);
            } catch (const std::exception &error) {
                AT_WARN("Field '{}.{}' failed to deserialize: {}", name, info.name, error.what());
            }
        }
    }

    ComponentRegistry::ComponentRegistry() {
        registerBuiltinComponents();
    }

    void ComponentRegistry::registerBuiltinComponents() {
        add<SceneNodeComponent>("SceneNode")
                .display("Scene Node")
                .field("name", &SceneNodeComponent::name)
                .field("parent", &SceneNodeComponent::parent)
                .field("children", &SceneNodeComponent::children, FieldFlags::Hidden)
                .field("visible", &SceneNodeComponent::visible)
                .field("deleted", &SceneNodeComponent::deleted, FieldFlags::Hidden);

        add<TransformComponent>("Transform")
                .field("translation", &TransformComponent::translation)
                .field("rotation", &TransformComponent::rotation, FieldFlags::Radians)
                .field("scale", &TransformComponent::scale);

        add<ModelComponent>("Model")
                .field("mesh", &ModelComponent::meshHandle, FieldFlags::AssetRef);

        add<MaterialComponent>("Material")
                .field("material", &MaterialComponent::materialHandle, FieldFlags::AssetRef);

        add<CameraComponent>("Camera")
                .field("projection", &CameraComponent::projection)
                .field("renderMode", &CameraComponent::renderMode)
                .field("perspectiveFovY", &CameraComponent::perspectiveFovY, FieldFlags::Radians)
                .field("orthographicHalfHeight", &CameraComponent::orthographicHalfHeight)
                .field("nearPlane", &CameraComponent::nearPlane).range(0.001f, 10.0f, 0.01f)
                .field("farPlane", &CameraComponent::farPlane).range(1.0f, 100000.0f, 1.0f);
        // CameraComponent::camera is derived state, rebuilt by CameraSystem; not reflected.

        add<LightComponent>("Light")
                .field("type", &LightComponent::type)
                .field("color", &LightComponent::color, FieldFlags::Color)
                .field("intensity", &LightComponent::intensity).range(0.0f, 10000.0f, 0.1f)
                .field("range", &LightComponent::range).range(0.0f, 10000.0f, 0.1f)
                .field("direction", &LightComponent::direction)
                .field("innerConeAngle", &LightComponent::innerConeAngle, FieldFlags::Radians)
                .field("outerConeAngle", &LightComponent::outerConeAngle, FieldFlags::Radians)
                .field("width", &LightComponent::width)
                .field("height", &LightComponent::height)
                .field("rectRight", &LightComponent::rectRight)
                .field("rectUp", &LightComponent::rectUp);

        add<SkyboxComponent>("Skybox", ComponentFlags::SingleInstance)
                .field("skybox", &SkyboxComponent::skyboxHandle, FieldFlags::AssetRef)
                .field("irradiance", &SkyboxComponent::irradianceHandle, FieldFlags::AssetRef)
                .field("prefilter", &SkyboxComponent::prefilterHandle, FieldFlags::AssetRef);

        add<PostProcessingVolumeComponent>("PostProcessingVolume", ComponentFlags::SingleInstance)
                .display("Post Processing Volume")
                .field("tonemapping", &PostProcessingVolumeComponent::tonemapping)
                .field("exposure", &PostProcessingVolumeComponent::exposure).range(0.0f, 20.0f, 0.01f)
                .field("contrast", &PostProcessingVolumeComponent::contrast).range(0.0f, 4.0f, 0.01f)
                .field("saturation", &PostProcessingVolumeComponent::saturation).range(0.0f, 4.0f, 0.01f)
                .field("colorTint", &PostProcessingVolumeComponent::colorTint, FieldFlags::Color)
                .field("bloomEnabled", &PostProcessingVolumeComponent::bloomEnabled)
                .field("bloomStrength", &PostProcessingVolumeComponent::bloomStrength).range(0.0f, 20.0f, 0.01f)
                .field("vignetteEnabled", &PostProcessingVolumeComponent::vignetteEnabled)
                .field("vignetteStrength", &PostProcessingVolumeComponent::vignetteStrength).range(0.0f, 20.0f, 0.01f);

        add<ScriptComponent>("Script")
                .field("scripts", &ScriptComponent::scripts);

        // Editor/runtime markers: live in the registry, never on disk.
        add<EditorCameraComponent>("EditorCamera", ComponentFlags::Transient | ComponentFlags::HideInInspector);
        add<TransientComponent>("Transient", ComponentFlags::Transient | ComponentFlags::HideInInspector);
    }

    ComponentType &ComponentRegistry::emplaceType(std::string name, uint32_t id, size_t size, uint32_t flags) {
        if (const auto it = byId_.find(id); it != byId_.end()) {
            ComponentType &existing = *it->second;
            if (existing.name != name) {
                AT_WARN("Component type already registered as '{}', ignoring new name '{}'", existing.name, name);
            }
            return existing;
        }

        if (const auto it = byName_.find(name); it != byName_.end()) {
            AT_ERROR("Component name '{}' is already taken by a different type; registration ignored", name);
            return *it->second;
        }

        const ModuleToken owner = scopeStack_.empty() ? EngineOwner : scopeStack_.back();

        auto type = std::make_unique<ComponentType>();
        type->display = name;
        type->name = std::move(name);
        type->id = id;
        type->size = size;
        type->flags = flags | (owner == EngineOwner ? 0u : ComponentFlags::GameDefined);
        type->owner = owner;

        ComponentType *raw = type.get();
        types_.push_back(std::move(type));
        byName_.emplace(raw->name, raw);
        byId_.emplace(id, raw);

        AT_TRACE("Registered component '{}' (owner {})", raw->name, owner);
        return *raw;
    }

    const ComponentType *ComponentRegistry::find(std::string_view name) const {
        const auto it = byName_.find(std::string{name});
        return it == byName_.end() ? nullptr : it->second;
    }

    const ComponentType *ComponentRegistry::findById(uint32_t id) const {
        const auto it = byId_.find(id);
        return it == byId_.end() ? nullptr : it->second;
    }

    std::vector<const ComponentType *> ComponentRegistry::all() const {
        std::vector<const ComponentType *> out;
        out.reserve(types_.size());
        for (const auto &type: types_) {
            out.push_back(type.get());
        }
        return out;
    }

    std::vector<const ComponentType *> ComponentRegistry::ownedBy(ModuleToken owner) const {
        std::vector<const ComponentType *> out;
        for (const auto &type: types_) {
            if (type->owner == owner) {
                out.push_back(type.get());
            }
        }
        return out;
    }

    ComponentRegistry::ModuleToken ComponentRegistry::openScope(std::string label) {
        const ModuleToken token = nextToken_++;
        scopeLabels_.emplace(token, std::move(label));
        scopeStack_.push_back(token);
        return token;
    }

    void ComponentRegistry::closeScope() {
        if (scopeStack_.empty()) {
            AT_WARN("ComponentRegistry::closeScope with no open scope");
            return;
        }
        scopeStack_.pop_back();
    }

    size_t ComponentRegistry::unregisterOwner(ModuleToken owner) {
        if (owner == EngineOwner) {
            AT_WARN("Refusing to unregister the engine's built-in components");
            return 0;
        }

        size_t removed = 0;
        for (auto it = types_.begin(); it != types_.end();) {
            if ((*it)->owner != owner) {
                ++it;
                continue;
            }

            byName_.erase((*it)->name);
            byId_.erase((*it)->id);
            it = types_.erase(it);
            ++removed;
        }

        std::erase(scopeStack_, owner);
        scopeLabels_.erase(owner);

        if (removed > 0) {
            AT_TRACE("Unregistered {} component type(s) from scope {}", removed, owner);
        }
        return removed;
    }

    std::string_view ComponentRegistry::scopeLabel(ModuleToken owner) const {
        const auto it = scopeLabels_.find(owner);
        return it == scopeLabels_.end() ? std::string_view{} : std::string_view{it->second};
    }
}

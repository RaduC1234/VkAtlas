#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/core/type_info.hpp>
#include <entt/entity/registry.hpp>

#include "core/Core.hpp"
#include "entity/ComponentTypes.hpp"
#include "entity/FieldTraits.hpp"

namespace Atlas {
    template<typename T>
    class ComponentBuilder;

    /// The table of every component type the engine and the loaded game modules know about.
    /// Owned by the host (today Application), handed to whoever needs it; a module registers
    /// inside a scope and the registry drops its entries when the module unloads, which is what
    /// makes hot reload safe. Not copyable or movable: references to it are handed out and the
    /// registered operations are bound to this instance.
    class ATLAS_API ComponentRegistry {
    public:
        using ModuleToken = uint32_t;
        static constexpr ModuleToken EngineOwner = 0;

        ComponentRegistry();

        ComponentRegistry(const ComponentRegistry &) = delete;
        ComponentRegistry &operator=(const ComponentRegistry &) = delete;
        ComponentRegistry(ComponentRegistry &&) = delete;
        ComponentRegistry &operator=(ComponentRegistry &&) = delete;

        /// Registers a component type under a name that is stable on disk. Registering the same
        /// type twice returns a builder over the existing entry, so repeat calls are harmless.
        template<typename T>
        ComponentBuilder<T> add(std::string name, uint32_t flags = ComponentFlags::None);

        const ComponentType *find(std::string_view name) const;
        const ComponentType *findById(uint32_t id) const;

        template<typename T>
        const ComponentType *find() const {
            return findById(static_cast<uint32_t>(entt::type_hash<T>::value()));
        }

        std::vector<const ComponentType *> all() const;
        std::vector<const ComponentType *> ownedBy(ModuleToken owner) const;
        size_t size() const { return types_.size(); }

        /// Opens a registration scope. Everything added until closeScope() is attributed to the
        /// returned token.
        ModuleToken openScope(std::string label);
        void closeScope();

        /// Removes every type registered under `owner`. Does not touch live registries — unload
        /// the world first, or the erased types become unreachable data in it.
        size_t unregisterOwner(ModuleToken owner);

        std::string_view scopeLabel(ModuleToken owner) const;

    private:
        ComponentType &emplaceType(std::string name, uint32_t id, size_t size, uint32_t flags);
        void registerBuiltinComponents();

        std::vector<std::unique_ptr<ComponentType> > types_;
        std::unordered_map<std::string, ComponentType *> byName_;
        std::unordered_map<uint32_t, ComponentType *> byId_;
        std::unordered_map<ModuleToken, std::string> scopeLabels_;
        std::vector<ModuleToken> scopeStack_;
        ModuleToken nextToken_ = 1;
    };

    /// Fluent field registration. Held only during registration; never stored.
    template<typename T>
    class ComponentBuilder {
    public:
        explicit ComponentBuilder(ComponentType &type) : type_(&type) {
        }

        template<typename M>
        ComponentBuilder &field(std::string name, M T::*member, uint32_t flags = FieldFlags::None) {
            FieldInfo info;
            info.display = name;
            info.name = std::move(name);
            info.typeName = std::string{entt::type_name<M>::value()};
            info.typeHash = static_cast<uint32_t>(entt::type_hash<M>::value());
            info.flags = flags;

            info.toJson = [member](const void *component, nlohmann::json &out, const FieldContext &context) {
                FieldTraits<M>::toJson(static_cast<const T *>(component)->*member, out, context);
            };
            info.fromJson = [member](void *component, const nlohmann::json &in, const FieldContext &context) {
                FieldTraits<M>::fromJson(static_cast<T *>(component)->*member, in, context);
            };
            info.address = [member](void *component) -> void * {
                return &(static_cast<T *>(component)->*member);
            };

            type_->fields.push_back(std::move(info));
            return *this;
        }

        /// Inspector hints for the field registered last.
        ComponentBuilder &range(float min, float max, float speed = 0.0f) {
            if (!type_->fields.empty()) {
                FieldInfo &info = type_->fields.back();
                info.min = min;
                info.max = max;
                info.speed = speed;
            }
            return *this;
        }

        ComponentBuilder &label(std::string display) {
            if (!type_->fields.empty()) {
                type_->fields.back().display = std::move(display);
            }
            return *this;
        }

        ComponentBuilder &display(std::string display) {
            type_->display = std::move(display);
            return *this;
        }

        const ComponentType &type() const { return *type_; }

    private:
        ComponentType *type_;
    };

    template<typename T>
    ComponentBuilder<T> ComponentRegistry::add(std::string name, uint32_t flags) {
        static_assert(std::is_default_constructible_v<T>, "Atlas components must be default constructible");

        ComponentType &type = emplaceType(std::move(name), static_cast<uint32_t>(entt::type_hash<T>::value()), sizeof(T), flags);

        if (!type.has) {
            type.has = [](const entt::registry &registry, entt::entity entity) {
                return registry.all_of<T>(entity);
            };
            type.remove = [](entt::registry &registry, entt::entity entity) {
                registry.remove<T>(entity);
            };

            if constexpr (std::is_empty_v<T>) {
                // Tag components have no storage to hand back.
                type.emplace = [](entt::registry &registry, entt::entity entity) -> void * {
                    registry.emplace_or_replace<T>(entity);
                    return nullptr;
                };
                type.tryGet = [](entt::registry &, entt::entity) -> void * { return nullptr; };
                type.tryGetConst = [](const entt::registry &, entt::entity) -> const void * { return nullptr; };
                type.copyTo = [](entt::registry &registry, entt::entity entity, const void *) {
                    registry.emplace_or_replace<T>(entity);
                };
                type.each = [](entt::registry &registry, const std::function<void(entt::entity, void *)> &visit) {
                    for (const entt::entity entity: registry.view<T>()) {
                        visit(entity, nullptr);
                    }
                };
            } else {
                type.emplace = [](entt::registry &registry, entt::entity entity) -> void * {
                    return &registry.emplace_or_replace<T>(entity);
                };
                type.tryGet = [](entt::registry &registry, entt::entity entity) -> void * {
                    return registry.try_get<T>(entity);
                };
                type.tryGetConst = [](const entt::registry &registry, entt::entity entity) -> const void * {
                    return registry.try_get<T>(entity);
                };
                type.copyTo = [](entt::registry &registry, entt::entity entity, const void *source) {
                    registry.emplace_or_replace<T>(entity, *static_cast<const T *>(source));
                };
                type.each = [](entt::registry &registry, const std::function<void(entt::entity, void *)> &visit) {
                    for (auto &&[entity, component]: registry.view<T>().each()) {
                        visit(entity, &component);
                    }
                };
            }
        }

        return ComponentBuilder<T>(type);
    }
}

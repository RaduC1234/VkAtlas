#pragma once

#include <exception>
#include <string>
#include <type_traits>
#include <vector>

#include <entt/entity/entity.hpp>
#include <nlohmann/json.hpp>

#include "asset/AssetHandle.hpp"
#include "asset/AssetManager.hpp"
#include "core/Log.hpp"
#include "entity/ComponentTypes.hpp"

namespace Atlas {
    /// How one field type moves to and from JSON. The default defers to nlohmann, so any type
    /// with an adl_serializer or NLOHMANN_DEFINE_TYPE_* works with no extra code — that covers
    /// arithmetic types, std::string, enums (ints, or strings via NLOHMANN_JSON_SERIALIZE_ENUM)
    /// and glm vectors (see core/Core.hpp).
    template<typename T>
    struct FieldTraits {
        static void toJson(const T &value, nlohmann::json &out, const FieldContext &) {
            out = value;
        }

        static void fromJson(T &value, const nlohmann::json &in, const FieldContext &) {
            in.get_to(value);
        }
    };

    /// Asset references serialize as their virtual path and are re-stored through the
    /// AssetManager on load. A missing AssetManager or an unreadable asset leaves the handle
    /// invalid rather than throwing out of a level load.
    template<AssetType A>
    struct FieldTraits<AssetHandle<A> > {
        static void toJson(const AssetHandle<A> &handle, nlohmann::json &out, const FieldContext &) {
            out = handle.path();
        }

        static void fromJson(AssetHandle<A> &handle, const nlohmann::json &in, const FieldContext &context) {
            handle = AssetHandle<A>::invalid();

            if (!in.is_string()) {
                return;
            }

            std::string path = in.get<std::string>();
            if (path.empty()) {
                return;
            }

            if (context.resolveAssetPath) {
                path = context.resolveAssetPath(path);
            }

            if (!context.assets) {
                AT_WARN("Cannot resolve asset '{}': no AssetManager in field context", path);
                return;
            }

            try {
                handle = context.assets->store<A>(path);
            } catch (const std::exception &error) {
                AT_WARN("Failed to load asset '{}': {}", path, error.what());
            }
        }
    };

    /// Entity references go through the context, because only the caller knows its id scheme.
    template<>
    struct FieldTraits<entt::entity> {
        static void toJson(const entt::entity &value, nlohmann::json &out, const FieldContext &context) {
            if (context.writeEntity) {
                out = context.writeEntity(value);
            } else {
                out = static_cast<uint32_t>(value);
            }
        }

        static void fromJson(entt::entity &value, const nlohmann::json &in, const FieldContext &context) {
            if (context.readEntity) {
                value = context.readEntity(in);
            } else if (in.is_number_unsigned()) {
                value = static_cast<entt::entity>(in.get<uint32_t>());
            } else {
                value = entt::null;
            }
        }
    };

    /// Raw JSON passes through untouched, for schemaless blobs.
    template<>
    struct FieldTraits<nlohmann::json> {
        static void toJson(const nlohmann::json &value, nlohmann::json &out, const FieldContext &) {
            out = value;
        }

        static void fromJson(nlohmann::json &value, const nlohmann::json &in, const FieldContext &) {
            value = in;
        }
    };

    /// Vectors delegate elementwise, so vector<entity> and vector<AssetHandle<T>> work.
    template<typename T>
    struct FieldTraits<std::vector<T> > {
        static void toJson(const std::vector<T> &values, nlohmann::json &out, const FieldContext &context) {
            out = nlohmann::json::array();
            for (const T &value: values) {
                nlohmann::json element;
                FieldTraits<T>::toJson(value, element, context);
                out.push_back(std::move(element));
            }
        }

        static void fromJson(std::vector<T> &values, const nlohmann::json &in, const FieldContext &context) {
            values.clear();
            if (!in.is_array()) {
                return;
            }

            values.reserve(in.size());
            for (const nlohmann::json &element: in) {
                T value{};
                FieldTraits<T>::fromJson(value, element, context);
                values.push_back(std::move(value));
            }
        }
    };
}

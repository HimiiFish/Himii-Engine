#pragma once

#include <cstring>
#include <filesystem>
#include <string>
#include <map>
#include <vector>
#include <functional>
#include <limits>
#include <unordered_map>
#include "glm/glm.hpp"

#include "EngineCore/Core/Timestep.h"
#include "EngineCore/Core/UUID.h"

namespace Himii {

    class Scene;
    class Entity;

    enum class ScriptFieldType
    {
        None = 0,
        Float,
        Double,
        Bool,
        Char,
        Byte,
        Short,
        Int,
        Long,
        UByte,
        UShort,
        UInt,
        ULong,
        Vector2,
        Vector3,
        Vector4,
        Entity,
        String,
        KeyCode,
        Button
    };

    enum class ScriptInstanceFlags : int
    {
        None = 0,
        InvokeOnCreate = 1
    };

    /// 从当前程序集读取的字段说明，不写入场景。非有限的上下界表示未指定。
    struct ScriptInspectorField
    {
        std::string Name, Header, Tooltip;
        ScriptFieldType Type = ScriptFieldType::None;
        float Minimum = std::numeric_limits<float>::quiet_NaN();
        float Maximum = std::numeric_limits<float>::quiet_NaN();
        float Space = 0;
        int Lines = 0;
        bool Hidden = false;
        bool ReadOnly = false;
    };

    enum class ScriptReloadResult { Success, BuildFailed, LoadFailed, Superseded };

    struct ScriptFieldInstance
    {
        ScriptFieldType Type = ScriptFieldType::None;

        uint8_t m_Buffer[16]{};

        std::string StringValue;

        template<typename T>
        T GetValue() const
        {
            static_assert(sizeof(T) <= 16, "Type too large!");
            T value{};
            std::memcpy(&value, m_Buffer, sizeof(T));
            return value;
        }

        template<typename T>
        void SetValue(T value)
        {
            static_assert(sizeof(T) <= 16, "Type too large!");
            std::memcpy(m_Buffer, &value, sizeof(T));
        }
    };

    template<>
    inline std::string ScriptFieldInstance::GetValue<std::string>() const
    {
        return StringValue;
    }

    template<>
    inline void ScriptFieldInstance::SetValue<std::string>(std::string value)
    {
        StringValue = std::move(value);
    }

    using ScriptFieldMap = std::unordered_map<std::string, ScriptFieldInstance>;

    /// 与 C# Collision2DInfo 布局一致，供脚本碰撞回调使用。
    struct Collision2DInterop
    {
        uint64_t OtherEntityID = 0;
        glm::vec2 Normal{0.0f, 0.0f};
        glm::vec2 Point{0.0f, 0.0f};
    };

	class ScriptEngine
	{
	public:
		static void Init();
		static void Shutdown();

		static void LoadAssembly(const std::filesystem::path& filepath);
        /// 在主线程报告最终结果。项目切换或仍有更新的编译请求时跳过本轮加载。
        static bool RequestCompileAndReload(const std::filesystem::path& projectPath,
                std::function<void(ScriptReloadResult)> completed = {}, std::function<bool()> stillCurrent = {});
        /// 按托管声明顺序返回字段。引用仅在当前程序集有效期内可用。
        static const std::vector<ScriptInspectorField>& GetInspectorFields(const std::string& className);
        static std::filesystem::path GetGameAssemblyDllPath();
		static bool LoadAppAssembly(const std::filesystem::path& filepath);

		static void OnCreateEntity(Entity entity);
        static void OnRuntimeStart(Scene* scene);
        static void OnRuntimeStop();

		static void OnUpdateScript(Entity entity, Timestep ts);
        static void OnFixedUpdateScript(Entity entity, Timestep ts);
        static float GetScriptDeltaTime();

        /// 当前加载的游戏程序集中的可实例化实体类型，使用完整名称。
        static const std::vector<std::string>& GetEntityClassNames();
        /// 托管脚本接口是否已经就绪。
        static bool IsCoreLoaded();
        static bool EntityClassExists(const std::string &fullClassName);

        static void* InstantiateClass(UUID entityID, const std::string& className,
                                      ScriptInstanceFlags flags = ScriptInstanceFlags::InvokeOnCreate);
        
        static ScriptFieldMap& GetScriptFieldMap(Entity entity);

        static std::string GetFields(void *instanceHandle);
        static bool GetFloat(void *instanceHandle, const std::string &fieldName, float &outValue);
        static void SetFloat(void *instanceHandle, const std::string &fieldName, float value);

        static bool GetInt(void *instanceHandle, const std::string &fieldName, int &outValue);
        static void SetInt(void *instanceHandle, const std::string &fieldName, int value);

        static bool GetBool(void *instanceHandle, const std::string &fieldName, bool &outValue);
        static void SetBool(void *instanceHandle, const std::string &fieldName, bool value);

        static bool GetVector2(void *instanceHandle, const std::string &fieldName, glm::vec2 &outValue);
        static void SetVector2(void *instanceHandle, const std::string &fieldName, const glm::vec2 &value);
        static bool GetVector3(void *instanceHandle, const std::string &fieldName, glm::vec3 &outValue);
        static void SetVector3(void *instanceHandle, const std::string &fieldName, const glm::vec3 &value);
        static bool GetVector4(void *instanceHandle, const std::string &fieldName, glm::vec4 &outValue);
        static void SetVector4(void *instanceHandle, const std::string &fieldName, const glm::vec4 &value);

        static bool GetString(void *instanceHandle, const std::string &fieldName, std::string &outValue);
        static void SetString(void *instanceHandle, const std::string &fieldName, const std::string &value);

        static bool GetEntityField(void *instanceHandle, const std::string &fieldName, UUID &outEntityID);
        static void SetEntityField(void *instanceHandle, const std::string &fieldName, UUID entityID);

        static void OnCollisionEnter2D(Entity entity, Entity other, const Collision2DInterop &collision);
        static void OnCollisionExit2D(Entity entity, Entity other);
        static void OnTriggerEnter2D(Entity entity, Entity other, const Collision2DInterop &collision);
        static void OnTriggerExit2D(Entity entity, Entity other);

        enum class ScriptPointerEventType
        {
            Enter = 0,
            Exit = 1,
            Down = 2,
            Up = 3,
            Click = 4
        };
        static void OnPointerEvent(Entity entity, ScriptPointerEventType eventType);

        static void InvokeButtonOnClick(UUID entityIdentifier);
        /// 释放已从运行场景移除的脚本及其托管句柄。
        static void ReleaseEntityInstance(UUID identifier);
        static void ClearButtonOnClick(UUID entityIdentifier);

        /// 通知脚本用户交互更改了控件值。
        static void InvokeControlChanged(UUID entityIdentifier);

        static void* GetEntityScriptInstance(UUID entityID);

        static std::string Serialize(void* instanceHandle);
        static void Deserialize(void* instanceHandle, const std::string& json);

		static Scene* GetSceneContext();
        static bool IsRuntimeActive();
        static void SetActiveSceneRelativePath(const std::string& relativePath);
        static const std::string& GetActiveSceneRelativePath();

    private:
        static void InitInterop();
        static void ReleaseAllInstances();
        static void DestroyInstance(void* handle);

    private:
        static Scene* s_SceneContext;
        static std::string s_ActiveSceneRelativePath;
        static std::unordered_map<UUID, void*> s_EntityInstanceMap;
	};


}

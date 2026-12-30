#pragma once

#include "Core.h"

namespace Immortal
{

class Scene;
class EditorCamera;

/**
 * Optional editor hook used by SceneSerializer without coupling the SDK to
 * GameScene or the frame-graph renderer.
 */
class IMMORTAL_API SceneSerializerExtension
{
public:
    virtual ~SceneSerializerExtension() = default;

    virtual EditorCamera *GetEditorCameraForSerialization() = 0;
};

class IMMORTAL_API SceneSerializer : public IClass
{
public:
    SceneSerializer();

    ~SceneSerializer() = default;

    void Serialize(Scene *scene, const std::string &filepath);

    bool Deserialize(Scene *scene, const std::string &filepath);
};

}

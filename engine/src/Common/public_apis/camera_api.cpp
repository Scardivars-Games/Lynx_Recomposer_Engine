#include <lynx_public/API/camera_api.h>
#include <lynx/window/window.h>
#include <lynx/transform/transform_component.h>
#include <lynx_public/API/transform_api.h>
#include "lynx/camera/camera_components.h"

using namespace lynx::ecs;
using namespace lynx::engine::api;
using namespace lynx::maths;
using namespace lynx::ecs::components;

lynx::ecs::components::CameraComponent* lynx::engine::api::CameraAPI::mainCamera = nullptr;

void CameraAPI::Init(const lynx::EngineContext* context) {
    p_coordinator = context->p_coordinator.get();
    p_cameraSystem = p_coordinator->getSystem<lynx::ecs::systems::CameraSystem>().get();
}

//Necesita ejecutarse antes que cualquier script que lo consulte.
void CameraAPI::GetMainCameraPointer() {
    if(mainCamera == nullptr)
        mainCamera = p_cameraSystem->getMainCamera();

    ProcessDeferredTasks();
}

void CameraAPI::ResetMainCameraPointer() {
    mainCamera = nullptr;
}

//Toma la screenPos, y la normaliza a [-1, 1]
vec2 CameraAPI::ScreenToNDC(const vec2& screenPos){
    //Obtener tamaño de la ventana
    auto screenSize = vec2(lynx::window::IWindow::getWidth(), lynx::window::IWindow::getHeight());
    return vec2(
        (2.0f * screenPos.x / screenSize.x) - 1.0f, 
        (2.0f * screenPos.y / screenSize.y) - 1.0f
    );
}

vec3 CameraAPI::NDCToWorld(const CameraComponent* camera, const vector::Vector2& ndcPos){
    matrix::mat4 invVP = matrix::inverse(camera->viewProjectionMatrix);

    vec4 clipPos(ndcPos.x, ndcPos.y, 0.0f, 1.0f);
    vec4 worldPos4 = invVP * clipPos;

    //Division de perspectiva
    if(std::abs(worldPos4.w) > 0.0000001f) {
        worldPos4.x /= worldPos4.w;
        worldPos4.y /= worldPos4.w;
        worldPos4.z /= worldPos4.w;
    }

    return vec3(worldPos4.x, worldPos4.y, worldPos4.z);
}

void CameraAPI::ProcessDeferredTasks() {
    if(defferedTask.empty()) return;

    auto taskToRun = std::move(defferedTask);
    defferedTask.clear();

    for(auto& task : taskToRun){
        task();
    }
}

//Funciones públicas 
vec2 CameraAPI::ConvertScreenToNDC(const vec2& screenPos){
    return ScreenToNDC(screenPos);
}

vec3 CameraAPI::ConvertNDCToWorld(const lynx::ecs::components::CameraComponent* camera, const vec2& ndcPos){
    return NDCToWorld(camera, ndcPos);
}

vec3 CameraAPI::ConvertScreenToWorld(const lynx::ecs::components::CameraComponent* camera, const vec2& screenPos){
    return NDCToWorld(camera, ScreenToNDC(screenPos));
}

void CameraAPI::MakeMainCameraFollowThisEntity(Entity entityToFollow) {
    //GetMainCameraPointer();
    if(mainCamera == nullptr) {
        //Necesito deferir el inicio para el siguiente frame
        defferedTask.push_back([entityToFollow]() {
            CameraAPI::MakeMainCameraFollowThisEntity(entityToFollow);
        });
        return;
    }
    mainCamera->toFollowEntity = entityToFollow;

    auto* cameraTransform = p_coordinator->getComponent<components::TransformComponent>(mainCamera->cameraEntity);
    auto* toFollowTransform = p_coordinator->getComponent<components::TransformComponent>(entityToFollow);

    if(cameraTransform && toFollowTransform) {
        mainCamera->cameraOffsetWithFollowEntity = cameraTransform->position - toFollowTransform->position;
    } 
    //Aunque lo anterior es necesario para imitar el cinemachine de unity, de momento vamos a ser brutos y forzar a ser hijo del objeto a seguir
    //TransformAPI::AddChildren(entityToFollow, mainCamera->cameraEntity);
}
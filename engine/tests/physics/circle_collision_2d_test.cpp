#include <lynx/physics/collider_proxy_builder_2d.h>
#include <lynx/physics/narrow_phase_2d.h>
#include <lynx/physics/physics_2d_system.h>
#include <lynx/render/renderer.h>
#include <lynx/resources/assets_manager.h>
#include <lynx/resources/materials_manager.h>
#include <lynx/resources/mesh_manager.h>
#include <lynx/resources/render_pipeline_manager.h>
#include <lynx/resources/scene_manager.h>
#include <lynx/resources/shaders_manager.h>
#include <lynx/resources/texture_manager.h>
#include <lynx/window/window.h>

#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <string_view>

namespace {
    using namespace lynx::ecs::components;
    using namespace lynx::ecs::components::physics;
    using lynx::physics::ColliderProxyBuilder2D;
    using lynx::physics::ColliderProxy2D;
    using lynx::physics::NarrowPhase2D;
    using lynx::maths::vector::vec2;
    using lynx::maths::vector::vec3;

    bool expect(bool condition, std::string_view description) {
        if(!condition) {
            std::cerr << "[ERROR] " << description << '\n';
        }
        return condition;
    }

    bool near(float a, float b) {
        return std::abs(a - b) < 0.0001f;
    }

    ColliderProxy2D circle(
        lynx::ecs::Entity entity, vec2 center, float radius, vec2 movement = vec2{0.0f}
    ) {
        TransformComponent transform{};
        transform.position.x = center.x;
        transform.position.y = center.y;
        auto proxy = ColliderProxyBuilder2D::FromCircle(
            entity, transform, Rigidbody2D{}, CircleCollider2D{.radius = radius},
            EntityMetadataComponent{}
        ).value();
        proxy.stepTranslation = movement;
        return proxy;
    }

    struct PhysicsFixture {
        lynx::EngineContext context{};
        lynx::ecs::systems::PhysicsSystem2D physics;

        explicit PhysicsFixture(bool realistic = false) {
            context.runtimeConfiguration = std::make_unique<lynx::core::RuntimeConfiguration>();
            context.runtimeConfiguration->ecs.initialEntityCapacity = 16;
            auto& options = context.runtimeConfiguration->physics;
            options.updatedPerSecond = 60.0;
            options.collisionMatrix[0] = static_cast<uint32_t>(LayerSystem::Default);
            options.solveRealisticCollision = realistic;

            context.p_jobSystem = std::make_unique<lynx::job_system::JobSystem>();
            context.p_jobSystem->Initializate();
            context.p_coordinator = std::make_unique<lynx::ecs::ECSCoordinator>();
            auto& ecs = *context.p_coordinator;
            ecs.init(&context);
            ecs.registerComponent<EntityMetadataComponent>();
            ecs.registerComponent<TransformComponent>();
            ecs.registerComponent<TransformOrder>();
            physics.Init(&context);
        }

        ~PhysicsFixture() { context.p_jobSystem->StopJobSystem(); }
    };

    bool testPhysicsUpdate(bool trigger) {
        PhysicsFixture fixture;
        auto& ecs = *fixture.context.p_coordinator;
        auto& physics = fixture.physics;
        const auto wall = ecs.createEntity();
        ecs.setComponent(wall, TransformComponent{});
        ecs.setComponent(wall, Rigidbody2D{.isStatic = true});
        ecs.setComponent(wall, BoxCollider2D{.halfExtents = vec2{0.1f, 1.0f}});

        const auto ball = ecs.createEntity();
        ecs.setComponent(ball, TransformComponent{.position = vec3{-10.0f, 0.0f, 0.0f}});
        ecs.setComponent(ball, Rigidbody2D{
            .velocity = vec2{1200.0f, 0.0f}, .terminalVelocity = 1200.0f, .usesGravity = false
        });
        ecs.setComponent(ball, CircleCollider2D{.isTrigger = trigger});
        physics.entities = {wall, ball};
        physics.Update();

        const auto* order = ecs.getComponent<TransformOrder>(ball);
        const auto* collision = ecs.getComponent<CollisionComponent2D>(ball);
        bool success = expect(order && near(order->translation.x, trigger ? 20.0f : 9.4f),
            trigger ? "trigger allows the circle to cross the wall" : "solver stops the circle at the thin wall");
        success &= expect(collision && collision->contacts.size() == 1 &&
            collision->contacts.front().phase == CollisionPhase2D::Enter &&
            collision->contacts.front().isTrigger == trigger,
            "physics publishes the circle contact through the ECS");

        if(trigger) {
            physics.Update();
            success &= expect(collision && collision->contacts.size() == 1 &&
                collision->contacts.front().phase == CollisionPhase2D::Exit,
                "crossing trigger publishes exit on the following tick");
        }

        return success;
    }

    bool testKinematicContact(
        bool realistic, float targetMass, float targetMotion,
        float expectedDriver, float expectedTarget, std::string_view description,
        bool teleport = false, bool reverseOrder = false
    ) {
        PhysicsFixture fixture(realistic);
        auto& ecs = *fixture.context.p_coordinator;
        auto& physics = fixture.physics;

        const auto first = ecs.createEntity();
        const auto second = ecs.createEntity();
        const auto driver = reverseOrder ? second : first;
        const auto target = reverseOrder ? first : second;
        ecs.setComponent(driver, TransformComponent{.position = vec3{-3.0f, 0.0f, 0.0f}});
        ecs.setComponent(driver, Rigidbody2D{.isKinematic = true});
        ecs.setComponent(driver, CircleCollider2D{});
        ecs.setComponent(target, TransformComponent{});
        ecs.setComponent(target, Rigidbody2D{.mass = targetMass, .isKinematic = true});
        ecs.setComponent(target, BoxCollider2D{});

        // Las órdenes publicadas por Translate y SetPosition entran al fixed update aquí.
        PhysicsOrder driverOrder{};
        driverOrder.hasOrders = true;
        if(teleport) {
            driverOrder.hasTeleport = true;
            driverOrder.targetPosition = vec2{-0.75f, 0.0f};
        } else {
            driverOrder.accumulatedTranslation = vec2{4.0f, 0.0f};
        }
        ecs.setComponent(driver, std::move(driverOrder));
        ecs.setComponent(target, PhysicsOrder{
            .accumulatedTranslation = vec2{targetMotion, 0.0f},
            .hasOrders = true
        });

        physics.entities = {driver, target};
        physics.Update();
        const auto translationX = [&](auto entity) {
            const auto* order = ecs.getComponent<TransformOrder>(entity);
            return order ? order->translation.x : 0.0f;
        };
        bool success = expect(
            near(translationX(driver), expectedDriver) && near(translationX(target), expectedTarget),
            description
        );
        success &= expect(
            ecs.getComponent<Rigidbody2D>(driver)->velocity.x == 0.0f &&
            ecs.getComponent<Rigidbody2D>(target)->velocity.x == 0.0f,
            "kinematic contact does not store physical velocity"
        );
        return success;
    }
}

int main() {
    bool success = true;
    TransformComponent transform{};
    transform.position = vec3{2.0f, 3.0f, 0.0f};
    transform.scale = vec3{-2.0f, 1.0f, 1.0f};
    transform.rotation.z = 90.0f;

    const CircleCollider2D shape{.offset = vec2{1.0f, 0.0f}, .isTrigger = true};
    const auto scaled = ColliderProxyBuilder2D::FromCircle(
        1, transform, Rigidbody2D{}, shape, EntityMetadataComponent{}
    );
    success &= expect(scaled && scaled->worldVertices.empty() && scaled->isTrigger &&
        near(scaled->circleRadius(), 1.0f) && near(scaled->bounds.center.x, 2.0f) &&
        near(scaled->bounds.center.y, 5.0f) && near(scaled->maximumRadius, 3.0f),
        "scaled and reflected offset rotates about the transform pivot");

    for(float radius : {0.0f, -1.0f, std::numeric_limits<float>::infinity()}) {
        success &= expect(!ColliderProxyBuilder2D::FromCircle(
            1, transform, Rigidbody2D{}, CircleCollider2D{.radius = radius},
            EntityMetadataComponent{}
        ), "invalid radius is rejected");
    }

    const auto box = ColliderProxyBuilder2D::FromBox(
        2, TransformComponent{}, Rigidbody2D{},
        BoxCollider2D{.halfExtents = vec2{0.1f, 1.0f}}, EntityMetadataComponent{}
    ).value();
    auto fast = circle(1, vec2{-10.0f, 0.2f}, 0.5f, vec2{20.0f, 0.0f});
    fast.isTrigger = true;
    const auto face = NarrowPhase2D::Sweep(fast, box);
    const auto reversedFace = NarrowPhase2D::Sweep(box, fast);
    success &= expect(face && reversedFace && face->isTrigger &&
        near(face->timeOfImpact, 0.47f) && near(face->normal.x, -1.0f) &&
        near(reversedFace->normal.x, 1.0f) && near(face->point.x, -0.1f) &&
        near(face->point.y, 0.2f), "fast circle hits thin box and mirrors the normal");

    const auto corner = NarrowPhase2D::Sweep(
        circle(1, vec2{-10.0f, 1.4f}, 0.5f, vec2{20.0f, 0.0f}), box
    );
    success &= expect(corner && near(corner->timeOfImpact, 0.48f) &&
        near(corner->normal.x, -0.6f) && near(corner->normal.y, 0.8f) &&
        near(corner->point.x, -0.1f) && near(corner->point.y, 1.0f),
        "corner sweep uses the rounded vertex and reports the contact point");
    success &= expect(!NarrowPhase2D::Sweep(
        circle(1, vec2{-10.0f, 1.51f}, 0.5f, vec2{20.0f, 0.0f}), box
    ), "circle just outside the rounded silhouette misses");

    const auto triangle = ColliderProxyBuilder2D::FromPolygon(
        2, TransformComponent{}, Rigidbody2D{},
        ConvexPolygonCollider2D{.vertices = {
            vec2{-1.0f, -1.0f}, vec2{1.0f, -1.0f}, vec2{0.0f, 1.0f}
        }}, EntityMetadataComponent{}
    ).value();
    const auto small = circle(1, vec2{0.0f}, 0.1f);
    const auto inside = NarrowPhase2D::Test(small, triangle);
    const auto reversedInside = NarrowPhase2D::Test(triangle, small);
    success &= expect(inside && reversedInside &&
        inside->containment == Containment2D::AInsideB &&
        reversedInside->containment == Containment2D::BInsideA &&
        near(inside->penetration, 0.1f + 1.0f / std::sqrt(5.0f)) &&
        near(inside->normal.x, -reversedInside->normal.x),
        "contained circle escapes through the nearest polygon face");
    const auto surrounding = NarrowPhase2D::Test(circle(1, vec2{0.0f}, 2.0f), triangle);
    success &= expect(surrounding && surrounding->containment == Containment2D::BInsideA,
        "polygon containment checks every vertex");

    const auto coincident = NarrowPhase2D::Test(small, circle(2, vec2{0.0f}, 0.1f));
    const auto reversedCoincident = NarrowPhase2D::Test(circle(2, vec2{0.0f}, 0.1f), small);
    success &= expect(coincident && reversedCoincident &&
        near(coincident->penetration, 0.2f) &&
        near(coincident->normal.x, -reversedCoincident->normal.x),
        "coincident circles have a deterministic mirrored normal");

    auto movingA = circle(1, vec2{-5.0f, 0.0f}, 1.0f, vec2{6.0f, 0.0f});
    const auto movingB = circle(2, vec2{5.0f, 0.0f}, 1.0f, vec2{-4.0f, 0.0f});
    movingA.stepRotation = 4.0f;
    const auto impact = NarrowPhase2D::Sweep(movingA, movingB);
    success &= expect(impact && !impact->usedAngularSweep &&
        near(impact->timeOfImpact, 0.8f) && near(impact->point.x, 0.8f),
        "relative circle sweep ignores rotation about the center");

    const auto tangent = circle(1, vec2{2.0f, 0.0f}, 1.0f, vec2{1.0f, 0.0f});
    const auto stationary = circle(2, vec2{0.0f}, 1.0f);
    success &= expect(NarrowPhase2D::AreTouching(tangent, stationary) &&
        !NarrowPhase2D::Test(tangent, stationary) &&
        !NarrowPhase2D::Sweep(tangent, stationary), "touching circles can move apart");

    auto orbiting = ColliderProxyBuilder2D::FromCircle(
        1, TransformComponent{}, Rigidbody2D{},
        CircleCollider2D{.radius = 0.2f, .offset = vec2{2.0f, 0.0f}},
        EntityMetadataComponent{}
    ).value();
    orbiting.stepRotation = std::numbers::pi_v<float>;
    const auto angular = NarrowPhase2D::Sweep(orbiting, circle(2, vec2{0.0f, 2.0f}, 0.2f));
    const float expectedTime = 0.5f - 2.0f * std::asin(0.1f) / std::numbers::pi_v<float>;
    success &= expect(angular && angular->usedAngularSweep &&
        near(angular->timeOfImpact, expectedTime),
        "offset circle impacts along its arc between clear start and end poses");

    success &= testPhysicsUpdate(false);
    success &= testPhysicsUpdate(true);
    success &= testKinematicContact(false, 500.0f, 0.0f, 2.0f, 0.0f,
        "simple resolution leaves the stationary kinematic body in place");
    success &= testKinematicContact(false, 1.0f, 0.0f, 2.0f, 0.0f,
        "simple resolution is independent of mass", false, true);
    success &= testKinematicContact(false, 1.0f, 1.0f, 3.0f, 1.0f,
        "simple resolution preserves the leading body's command");
    success &= testKinematicContact(false, 1.0f, -4.0f, 1.0f, -1.0f,
        "simple resolution stops both inward commands in a head-on collision");
    success &= testKinematicContact(true, 500.0f, 0.0f, 2.0f, 0.0f,
        "realistic resolution blocks a light body against a much heavier body");
    success &= testKinematicContact(true, 2.0f, 0.0f, 2.0f + 2.0f / 3.0f, 2.0f / 3.0f,
        "realistic resolution distributes the response using the masses");
    success &= testKinematicContact(true, 500.0f, 1.0f, 3.0f, 1.0f,
        "realistic resolution preserves the heavy leading body's command");
    success &= testKinematicContact(false, 1.0f, 0.0f, 2.0f, 0.0f,
        "simple resolution corrects the kinematic body teleported into contact", true);
    success &= testKinematicContact(true, 500.0f, 0.0f, 2.0f, 0.0f,
        "realistic resolution applies the mass limit to a teleport overlap", true);
    return success ? 0 : 1;
}

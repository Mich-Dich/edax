// jolt_c.h implemented on Jolt Physics: the C++ code Jolt needs (allocator, factory, job system, temp allocator, layer
// interfaces, contact listener, filters), driven by the plain data that comes from Edax.

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/JobSystemWithBarrier.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/PlaneShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/TaperedCapsuleShape.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>
#include <Jolt/Physics/SoftBody/SoftBodyCreationSettings.h>
#include <Jolt/Physics/SoftBody/SoftBodyMotionProperties.h>
#include <Jolt/Physics/SoftBody/SoftBodySharedSettings.h>
#include <Jolt/Physics/StateRecorderImpl.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/Renderer/DebugRendererSimple.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "jolt_c.h"

using namespace JPH;

// TYPES ===============================================================================================================

namespace {

    // The failure text of this thread (jc_last_error)
    thread_local std::string last_error;

    // World positions (jc_rvec3: f64 with JPH_DOUBLE_PRECISION, else f32)
    RVec3 rvec(jc_rvec3 v) { return RVec3(v.x, v.y, v.z); }

    jc_rvec3 rout(RVec3Arg v) { return jc_rvec3{ v.GetX(), v.GetY(), v.GetZ() }; }

    // Jolt's process-wide state (allocator, factory, registered types): made once, at the first shape or world, and
    // kept until the process ends, as shapes may outlive every world
    std::once_flag jolt_ready;

    void trace(const char* format, ...) {
        va_list list;
        va_start(list, format);
        char text[1024];
        vsnprintf(text, sizeof(text), format, list);
        va_end(list);
        std::fprintf(stderr, "jolt: %s\n", text);
    }

#ifdef JPH_ENABLE_ASSERTS
    bool assert_failed(const char* expression, const char* message, const char* file, uint line) {
        // The job pool running out (many processes on few cores) is one Jolt recovers from: it waits for a free job
        if (message && std::string(message) == "No jobs available!") {
            static std::once_flag said;
            std::call_once(said, [] {
                std::fprintf(stderr, "jolt: the job system ran out of jobs; waiting for one\n");
            });
            return false;
        }
        std::fprintf(stderr, "jolt: %s:%u: assertion failed: %s %s\n", file, line, expression, message ? message : "");
        return true;
    }
#endif

    void ensure_jolt() {
        std::call_once(jolt_ready, [] {
            RegisterDefaultAllocator();
            Trace = trace;
            JPH_IF_ENABLE_ASSERTS(AssertFailed = assert_failed;)
            Factory::sInstance = new Factory();
            RegisterTypes();
        });
    }

    // The layers of a world, as jc_world_settings gives them
    struct layer_table {
        uint32_t layer_count = 0;
        uint64_t collides[JC_MAX_LAYERS] = {};
        uint8_t  broadphase_of[JC_MAX_LAYERS] = {};
        uint32_t broadphase_count = 0;
        // per broadphase layer, the object layers in it
        uint64_t in_broadphase[JC_MAX_BROADPHASE_LAYERS] = {};

        bool collide(ObjectLayer a, ObjectLayer b) const {
            return a < layer_count && b < layer_count && (collides[a] >> b & 1u) != 0;
        }

        // the broadphase layers holding a layer of `layers`
        uint32_t broadphase_mask(uint64_t layers) const {
            uint32_t mask = 0;
            for (uint32_t b = 0; b < broadphase_count; ++b) {
                if ((in_broadphase[b] & layers) != 0) mask |= 1u << b;
            }
            return mask;
        }
    };

    class broadphase_layers final : public BroadPhaseLayerInterface {
    public:
        explicit broadphase_layers(const layer_table& table) : table_(table) {}

        uint GetNumBroadPhaseLayers() const override { return table_.broadphase_count; }

        BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override {
            return BroadPhaseLayer(layer < table_.layer_count ? table_.broadphase_of[layer] : 0);
        }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
        const char* GetBroadPhaseLayerName(BroadPhaseLayer) const override { return "layer"; }
#endif

    private:
        const layer_table& table_;
    };

    class object_vs_broadphase final : public ObjectVsBroadPhaseLayerFilter {
    public:
        explicit object_vs_broadphase(const layer_table& table) : table_(table) {}

        bool ShouldCollide(ObjectLayer layer, BroadPhaseLayer broadphase) const override {
            uint8_t b = broadphase.GetValue();
            return layer < table_.layer_count && b < table_.broadphase_count
                && (table_.collides[layer] & table_.in_broadphase[b]) != 0;
        }

    private:
        const layer_table& table_;
    };

    class object_vs_object final : public ObjectLayerPairFilter {
    public:
        explicit object_vs_object(const layer_table& table) : table_(table) {}

        bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override { return table_.collide(a, b); }

    private:
        const layer_table& table_;
    };

    // Query filters: the object layers of a mask
    class layer_mask_filter final : public ObjectLayerFilter {
    public:
        explicit layer_mask_filter(uint64_t layers) : layers_(layers) {}

        bool ShouldCollide(ObjectLayer layer) const override { return layer < 64 && (layers_ >> layer & 1u) != 0; }

    private:
        uint64_t layers_;
    };

    class broadphase_mask_filter final : public BroadPhaseLayerFilter {
    public:
        explicit broadphase_mask_filter(uint32_t mask) : mask_(mask) {}

        bool ShouldCollide(BroadPhaseLayer layer) const override { return (mask_ >> layer.GetValue() & 1u) != 0; }

    private:
        uint32_t mask_;
    };

    class ignore_filter final : public BodyFilter {
    public:
        explicit ignore_filter(uint32_t ignored) : ignored_(ignored) {}

        bool ShouldCollide(const BodyID& body) const override { return body.GetIndexAndSequenceNumber() != ignored_; }

        bool ShouldCollideLocked(const Body& body) const override {
            return body.GetID().GetIndexAndSequenceNumber() != ignored_;
        }

    private:
        uint32_t ignored_;
    };

    // Collects the contacts of a step; Jolt calls it from its worker threads
    class contact_collector final : public ContactListener {
    public:
        bool persisted = false;
        std::mutex mutex;
        std::vector<jc_contact> contacts;

        void OnContactAdded(const Body& a, const Body& b, const ContactManifold& manifold, ContactSettings&) override {
            add(a, b, manifold, JC_CONTACT_ADDED);
        }

        void OnContactPersisted(const Body& a, const Body& b, const ContactManifold& manifold,
            ContactSettings&) override {

            if (persisted) add(a, b, manifold, JC_CONTACT_PERSISTED);
        }

        void OnContactRemoved(const SubShapeIDPair& pair) override {
            jc_contact c{};
            c.body_a = pair.GetBody1ID().GetIndexAndSequenceNumber();
            c.body_b = pair.GetBody2ID().GetIndexAndSequenceNumber();
            c.kind = JC_CONTACT_REMOVED;
            std::lock_guard<std::mutex> lock(mutex);
            contacts.push_back(c);
        }

    private:
        void add(const Body& a, const Body& b, const ContactManifold& manifold, uint8_t kind) {
            jc_contact c{};
            c.body_a = a.GetID().GetIndexAndSequenceNumber();
            c.body_b = b.GetID().GetIndexAndSequenceNumber();
            RVec3 point = manifold.GetWorldSpaceContactPointOn1(0);
            c.point = rout(point);
            c.normal = jc_vec3{ manifold.mWorldSpaceNormal.GetX(), manifold.mWorldSpaceNormal.GetY(),
                manifold.mWorldSpaceNormal.GetZ() };
            c.depth = manifold.mPenetrationDepth;
            c.kind = kind;
            c.sensor = a.IsSensor() || b.IsSensor() ? 1 : 0;
            std::lock_guard<std::mutex> lock(mutex);
            contacts.push_back(c);
        }
    };

    // The step's jobs handed to the game's job system (jc_world_settings.queue_job). The stepping thread runs jobs
    // too while it waits at a barrier, so a step finishes even when the game's threads are busy
    class external_jobs final : public JobSystemWithBarrier {
    public:
        external_jobs(jc_job_queue queue, void* context, uint32_t concurrency) :
            JobSystemWithBarrier(cMaxPhysicsBarriers), queue_(queue), context_(context),
            concurrency_(int(std::max(concurrency, 1u))) {}

        // the game may still hold jobs it hasn't run: wait for them, as they point at this job system
        ~external_jobs() override {
            while (queued_.load(std::memory_order_acquire) != 0) std::this_thread::yield();
        }

        int GetMaxConcurrency() const override { return concurrency_; }

        JobHandle CreateJob(const char* name, ColorArg color, const JobFunction& function,
            uint32 dependencies) override {

            Job* job = new Job(name, color, this, function, dependencies);
            JobHandle handle(job);
            if (dependencies == 0) QueueJob(job);
            return handle;
        }

        void CreateJobs(const char* name, ColorArg color, const JobFunction& function, JobHandle* jobs, uint32 count,
            uint32 dependencies) override {

            for (uint32 i = 0; i < count; ++i) jobs[i] = CreateJob(name, color, function, dependencies);
        }

        // jc_job_run: runs the job and lets it go; the job system may only go away afterwards
        static void run(jc_job* handle) {
            Job* job = reinterpret_cast<Job*>(handle);
            external_jobs* system = static_cast<external_jobs*>(job->GetJobSystem());
            job->Execute();
            job->Release();
            system->queued_.fetch_sub(1, std::memory_order_acq_rel);
        }

    protected:
        void QueueJob(Job* job) override {
            job->AddRef();
            queued_.fetch_add(1, std::memory_order_acq_rel);
            queue_(context_, reinterpret_cast<jc_job*>(job));
        }

        void QueueJobs(Job** jobs, uint count) override {
            for (uint i = 0; i < count; ++i) QueueJob(jobs[i]);
        }

        void FreeJob(Job* job) override { delete job; }

    private:
        jc_job_queue          queue_;
        void*                 context_;
        int                   concurrency_;
        std::atomic<int64_t>  queued_{ 0 };
    };

    // Collects what Jolt draws into the lists of the world being drawn. One for the process (Jolt's debug renderer
    // is a singleton); jc_world_debug_draw holds `debug_mutex` while it draws
    class debug_collector final : public DebugRendererSimple {
    public:
        std::vector<jc_debug_line>*     lines = nullptr;
        std::vector<jc_debug_triangle>* triangles = nullptr;

        void DrawLine(RVec3Arg from, RVec3Arg to, ColorArg color) override {
            lines->push_back(jc_debug_line{ point_of(from), point_of(to), color.GetUInt32() });
        }

        void DrawTriangle(RVec3Arg a, RVec3Arg b, RVec3Arg c, ColorArg color, ECastShadow) override {
            triangles->push_back(jc_debug_triangle{ point_of(a), point_of(b), point_of(c), color.GetUInt32() });
        }

        void DrawText3D(RVec3Arg, const string_view&, ColorArg, float) override {}

    private:
        static jc_rvec3 point_of(RVec3Arg p) { return rout(p); }
    };

    std::mutex       debug_mutex;
    debug_collector* debug_renderer = nullptr;

    struct vehicle {
        Ref<VehicleConstraint> constraint;
        uint32_t               body;
    };

    struct ragdoll {
        Ref<Ragdoll> instance;
    };

    struct group_filter {
        Ref<GroupFilterTable> table;
        uint32_t              sub_groups;
    };

    // The friction and restitution combinations (jc_world_settings.*_combine)
    float combine(uint8_t mode, float a, float b) {
        switch (mode) {
            case JC_COMBINE_AVERAGE:  return 0.5f * (a + b);
            case JC_COMBINE_MIN:      return std::min(a, b);
            case JC_COMBINE_MAX:      return std::max(a, b);
            case JC_COMBINE_MULTIPLY: return a * b;
            default:                  return std::sqrt(a * b);
        }
    }

    template<uint8_t mode>
    float combine_friction(const Body& a, const SubShapeID&, const Body& b, const SubShapeID&) {
        return combine(mode, a.GetFriction(), b.GetFriction());
    }

    template<uint8_t mode>
    float combine_restitution(const Body& a, const SubShapeID&, const Body& b, const SubShapeID&) {
        return combine(mode, a.GetRestitution(), b.GetRestitution());
    }

    ContactConstraintManager::CombineFunction friction_function(uint8_t mode) {
        switch (mode) {
            case JC_COMBINE_AVERAGE:  return combine_friction<JC_COMBINE_AVERAGE>;
            case JC_COMBINE_MIN:      return combine_friction<JC_COMBINE_MIN>;
            case JC_COMBINE_MAX:      return combine_friction<JC_COMBINE_MAX>;
            case JC_COMBINE_MULTIPLY: return combine_friction<JC_COMBINE_MULTIPLY>;
            default:                  return combine_friction<JC_COMBINE_GEOMETRIC>;
        }
    }

    ContactConstraintManager::CombineFunction restitution_function(uint8_t mode) {
        switch (mode) {
            case JC_COMBINE_AVERAGE:   return combine_restitution<JC_COMBINE_AVERAGE>;
            case JC_COMBINE_MIN:       return combine_restitution<JC_COMBINE_MIN>;
            case JC_COMBINE_GEOMETRIC: return combine_restitution<JC_COMBINE_GEOMETRIC>;
            case JC_COMBINE_MULTIPLY:  return combine_restitution<JC_COMBINE_MULTIPLY>;
            default:                   return combine_restitution<JC_COMBINE_MAX>;
        }
    }

    struct joint {
        Ref<TwoBodyConstraint> constraint;
        uint32_t               body_a;
        uint32_t               body_b;
    };

    struct character {
        Ref<CharacterVirtual> virtual_character;
        uint16_t              layer;
        float                 step_up;
        float                 stick_down;
        float                 padding;
    };
}

struct jc_shape {
};

struct jc_world {
    layer_table                     layers;
    broadphase_layers               broadphase{ layers };
    object_vs_broadphase            object_broadphase{ layers };
    object_vs_object                object_object{ layers };
    contact_collector               listener;
    std::vector<jc_contact>         contacts;     // the last step's, sorted
    TempAllocatorImpl*              temp = nullptr;
    JobSystem*                      jobs = nullptr;
    PhysicsSystem*                  system = nullptr;
    std::map<uint32_t, joint>       joints;
    std::map<uint32_t, character>   characters;
    std::map<uint32_t, vehicle>     vehicles;
    std::map<uint32_t, ragdoll>     ragdolls;
    std::vector<group_filter>       group_filters;
    std::string                     saved;        // the last jc_world_save_state
    std::vector<jc_debug_line>      debug_lines;
    std::vector<jc_debug_triangle>  debug_triangles;
    uint32_t                        next_joint = 1;
    uint32_t                        next_character = 1;
    uint32_t                        next_vehicle = 1;
    uint32_t                        next_ragdoll = 1;
};

// INTERNAL FUNCTION IMPLEMENTATION ====================================================================================

namespace {

    Vec3 vec(jc_vec3 v) { return Vec3(v.x, v.y, v.z); }

    Quat quat(jc_quat q) { return Quat(q.x, q.y, q.z, q.w).Normalized(); }

    jc_vec3 out(Vec3 v) { return jc_vec3{ v.GetX(), v.GetY(), v.GetZ() }; }


    jc_quat out(Quat q) { return jc_quat{ q.GetX(), q.GetY(), q.GetZ(), q.GetW() }; }

    const Shape* shape_of(const jc_shape* s) { return reinterpret_cast<const Shape*>(s); }

    jc_shape* handle_of(const Shape* s) { return reinterpret_cast<jc_shape*>(const_cast<Shape*>(s)); }

    void fail(const std::string& text) { last_error = text; }

    // The created shape with one reference for the caller, or NULL and the error
    jc_shape* made(const ShapeSettings::ShapeResult& result) {
        if (result.HasError()) {
            fail(std::string(result.GetError().c_str()));
            return nullptr;
        }
        Shape* shape = result.Get().GetPtr();
        if (!shape) {
            fail("Jolt made no shape");
            return nullptr;
        }
        shape->AddRef();
        return handle_of(shape);
    }

    BodyID id_of(uint32_t body) { return BodyID(body); }

    // Calls `f` with the body locked for writing; false when it isn't in the world
    template<class F>
    bool with_body(jc_world* world, uint32_t body, F&& f) {
        if (body == JC_NO_BODY) return false;
        BodyLockWrite lock(world->system->GetBodyLockInterface(), id_of(body));
        if (!lock.Succeeded() || !lock.GetBody().IsInBroadPhase()) return false;
        f(lock.GetBody());
        return true;
    }

    template<class F>
    bool read_body(jc_world* world, uint32_t body, F&& f) {
        if (body == JC_NO_BODY) return false;
        BodyLockRead lock(world->system->GetBodyLockInterface(), id_of(body));
        if (!lock.Succeeded() || !lock.GetBody().IsInBroadPhase()) return false;
        f(lock.GetBody());
        return true;
    }

    // The body interface for calls that may wake bodies up or change the broadphase (it locks itself)
    BodyInterface& bodies(jc_world* world) { return world->system->GetBodyInterface(); }

    bool exists(jc_world* world, uint32_t body) {
        return read_body(world, body, [](const Body&) {});
    }

    EActivation activation(uint8_t activate) { return activate ? EActivation::Activate : EActivation::DontActivate; }

    EMotionType motion_of(uint8_t motion) {
        return motion == JC_MOTION_DYNAMIC ? EMotionType::Dynamic
            : motion == JC_MOTION_KINEMATIC ? EMotionType::Kinematic : EMotionType::Static;
    }

    // The table of a group filter id (nullptr for 0 or an unknown one)
    group_filter* group_filter_of(jc_world* world, uint32_t filter) {
        return filter == 0 || filter > world->group_filters.size() ? nullptr : &world->group_filters[filter - 1];
    }

    // Whether the body is a part of a ragdoll (removed only with it)
    bool in_ragdoll(jc_world* world, uint32_t body) {
        for (auto& [id, r] : world->ragdolls) {
            for (const BodyID& part : r.instance->GetBodyIDs()) {
                if (part.GetIndexAndSequenceNumber() == body) return true;
            }
        }
        return false;
    }

    void remove_vehicle(jc_world* world, std::map<uint32_t, vehicle>::iterator it) {
        world->system->RemoveStepListener(it->second.constraint);
        world->system->RemoveConstraint(it->second.constraint);
        world->vehicles.erase(it);
    }

    character* character_of(jc_world* world, uint32_t id) {
        auto it = world->characters.find(id);
        return it == world->characters.end() ? nullptr : &it->second;
    }
}

// FUNCTION IMPLEMENTATION =============================================================================================

extern "C" {

const uint8_t* jc_last_error(size_t* length) {
    *length = last_error.size();
    return reinterpret_cast<const uint8_t*>(last_error.c_str());
}

// ---- shapes --------------------------------------------------------------------------------------------------------

jc_shape* jc_shape_sphere(float radius) {
    ensure_jolt();
    if (!(radius > 0.0f)) {
        fail("a sphere needs a radius above 0");
        return nullptr;
    }
    return made(SphereShapeSettings(radius).Create());
}

jc_shape* jc_shape_box(jc_vec3 half_extent, float convex_radius) {
    ensure_jolt();
    float smallest = std::min(half_extent.x, std::min(half_extent.y, half_extent.z));
    if (!(smallest > 0.0f)) {
        fail("a box needs half extents above 0");
        return nullptr;
    }
    return made(BoxShapeSettings(vec(half_extent), std::min(convex_radius, smallest)).Create());
}

jc_shape* jc_shape_capsule(float half_height, float radius) {
    ensure_jolt();
    return made(CapsuleShapeSettings(half_height, radius).Create());
}

jc_shape* jc_shape_tapered_capsule(float half_height, float top_radius, float bottom_radius) {
    ensure_jolt();
    return made(TaperedCapsuleShapeSettings(half_height, top_radius, bottom_radius).Create());
}

jc_shape* jc_shape_cylinder(float half_height, float radius, float convex_radius) {
    ensure_jolt();
    float smallest = std::min(half_height, radius);
    return made(CylinderShapeSettings(half_height, radius, std::min(convex_radius, smallest)).Create());
}

jc_shape* jc_shape_convex_hull(const jc_vec3* points, size_t count, float convex_radius) {
    ensure_jolt();
    Array<Vec3> list;
    list.reserve(count);
    for (size_t i = 0; i < count; ++i) list.push_back(vec(points[i]));
    return made(ConvexHullShapeSettings(list, convex_radius).Create());
}

jc_shape* jc_shape_mesh(const jc_vec3* vertices, size_t vertex_count, const uint32_t* indices, size_t index_count) {
    ensure_jolt();
    if (index_count % 3 != 0) {
        fail("a mesh needs three indices per triangle");
        return nullptr;
    }
    VertexList list;
    list.reserve(vertex_count);
    for (size_t i = 0; i < vertex_count; ++i) list.push_back(Float3(vertices[i].x, vertices[i].y, vertices[i].z));
    IndexedTriangleList triangles;
    triangles.reserve(index_count / 3);
    for (size_t i = 0; i < index_count; i += 3) {
        if (indices[i] >= vertex_count || indices[i + 1] >= vertex_count || indices[i + 2] >= vertex_count) {
            fail("a mesh index is past the last vertex");
            return nullptr;
        }
        triangles.push_back(IndexedTriangle(indices[i], indices[i + 1], indices[i + 2]));
    }
    return made(MeshShapeSettings(std::move(list), std::move(triangles)).Create());
}

jc_shape* jc_shape_height_field(const float* samples, uint32_t side, jc_vec3 offset, jc_vec3 scale) {
    ensure_jolt();
    if (side < 4 || side % 2 != 0) {
        fail("a height field needs an even number of samples per side, at least 4");
        return nullptr;
    }
    return made(HeightFieldShapeSettings(samples, vec(offset), vec(scale), side).Create());
}

jc_shape* jc_shape_plane(jc_vec3 normal, float distance, float half_extent) {
    ensure_jolt();
    return made(PlaneShapeSettings(Plane(vec(normal).Normalized(), distance), nullptr, half_extent).Create());
}

jc_shape* jc_shape_compound(const jc_shape* const* shapes, const jc_vec3* positions, const jc_quat* rotations,
    size_t count) {
    ensure_jolt();

    if (count == 0) {
        fail("a compound needs at least one shape");
        return nullptr;
    }
    StaticCompoundShapeSettings settings;
    for (size_t i = 0; i < count; ++i) settings.AddShape(vec(positions[i]), quat(rotations[i]), shape_of(shapes[i]));
    return made(settings.Create());
}

jc_shape* jc_shape_scaled(const jc_shape* shape, jc_vec3 scale) {
    ensure_jolt();
    return made(ScaledShapeSettings(shape_of(shape), vec(scale)).Create());
}

jc_shape* jc_shape_moved(const jc_shape* shape, jc_vec3 position, jc_quat rotation) {
    ensure_jolt();
    return made(RotatedTranslatedShapeSettings(vec(position), quat(rotation), shape_of(shape)).Create());
}

jc_shape* jc_shape_offset_center_of_mass(const jc_shape* shape, jc_vec3 offset) {
    ensure_jolt();
    return made(OffsetCenterOfMassShapeSettings(vec(offset), shape_of(shape)).Create());
}

void jc_shape_add_ref(const jc_shape* shape) { shape_of(shape)->AddRef(); }

void jc_shape_release(const jc_shape* shape) { shape_of(shape)->Release(); }

void jc_shape_bounds(const jc_shape* shape, jc_vec3* min, jc_vec3* max) {
    AABox box = shape_of(shape)->GetLocalBounds();
    *min = out(box.mMin);
    *max = out(box.mMax);
}

jc_vec3 jc_shape_center_of_mass(const jc_shape* shape) { return out(shape_of(shape)->GetCenterOfMass()); }

float jc_shape_volume(const jc_shape* shape) { return shape_of(shape)->GetVolume(); }

// ---- worlds --------------------------------------------------------------------------------------------------------

jc_world* jc_world_create(const jc_world_settings* settings) {
    if (settings->layer_count == 0 || settings->layer_count > JC_MAX_LAYERS) {
        fail("a world needs 1 to 64 object layers");
        return nullptr;
    }
    if (settings->broadphase_count == 0 || settings->broadphase_count > JC_MAX_BROADPHASE_LAYERS) {
        fail("a world needs 1 to 16 broadphase layers");
        return nullptr;
    }
    for (uint32_t l = 0; l < settings->layer_count; ++l) {
        if (settings->broadphase_of[l] >= settings->broadphase_count) {
            fail("an object layer names a broadphase layer that doesn't exist");
            return nullptr;
        }
    }
    ensure_jolt();
    jc_world* world = new jc_world();
    layer_table& table = world->layers;
    table.layer_count = settings->layer_count;
    table.broadphase_count = settings->broadphase_count;
    for (uint32_t l = 0; l < settings->layer_count; ++l) {
        table.collides[l] = settings->collides[l];
        table.broadphase_of[l] = settings->broadphase_of[l];
        table.in_broadphase[settings->broadphase_of[l]] |= uint64_t(1) << l;
    }
    world->listener.persisted = settings->report_persisted != 0;
    world->temp = new TempAllocatorImpl(settings->temp_bytes > 0 ? settings->temp_bytes : 10u * 1024u * 1024u);
    if (settings->queue_job) {
        world->jobs = new external_jobs(settings->queue_job, settings->job_context, settings->job_concurrency);
    } else {
        world->jobs = new JobSystemThreadPool(cMaxPhysicsJobs, cMaxPhysicsBarriers, int(settings->threads));
    }
    world->system = new PhysicsSystem();
    world->system->Init(settings->max_bodies, settings->body_mutexes, settings->max_body_pairs,
        settings->max_contact_constraints, world->broadphase, world->object_broadphase, world->object_object);
    world->system->SetGravity(vec(settings->gravity));
    world->system->SetContactListener(&world->listener);
    world->system->SetCombineFriction(friction_function(settings->friction_combine));
    world->system->SetCombineRestitution(restitution_function(settings->restitution_combine));
    return world;
}

void jc_world_destroy(jc_world* world) {
    if (!world) return;
    world->characters.clear();
    while (!world->vehicles.empty()) remove_vehicle(world, world->vehicles.begin());
    for (auto& [id, j] : world->joints) world->system->RemoveConstraint(j.constraint);
    world->joints.clear();
    for (auto& [id, r] : world->ragdolls) r.instance->RemoveFromPhysicsSystem();
    world->ragdolls.clear();      // a ragdoll destroys its bodies
    BodyIDVector all;
    world->system->GetBodies(all);
    BodyInterface& body_interface = world->system->GetBodyInterface();
    for (const BodyID& id : all) {
        if (body_interface.IsAdded(id)) body_interface.RemoveBody(id);
        body_interface.DestroyBody(id);
    }
    delete world->system;
    delete world->jobs;
    delete world->temp;
    delete world;
}

uint32_t jc_world_step(jc_world* world, float seconds, uint32_t collision_steps) {
    world->listener.contacts.clear();
    EPhysicsUpdateError error = world->system->Update(seconds, int(std::max(collision_steps, 1u)), world->temp,
        world->jobs);
    world->contacts.swap(world->listener.contacts);
    std::sort(world->contacts.begin(), world->contacts.end(), [](const jc_contact& a, const jc_contact& b) {
        if (a.kind != b.kind) return a.kind < b.kind;
        if (a.body_a != b.body_a) return a.body_a < b.body_a;
        return a.body_b < b.body_b;
    });
    return uint32_t(error);
}

void jc_world_optimize(jc_world* world) { world->system->OptimizeBroadPhase(); }

void jc_world_set_gravity(jc_world* world, jc_vec3 gravity) { world->system->SetGravity(vec(gravity)); }

jc_vec3 jc_world_gravity(const jc_world* world) { return out(world->system->GetGravity()); }

uint32_t jc_world_body_count(const jc_world* world) { return world->system->GetNumBodies(); }

uint32_t jc_world_active_body_count(const jc_world* world) {
    return world->system->GetNumActiveBodies(EBodyType::RigidBody);
}

// ---- bodies --------------------------------------------------------------------------------------------------------

uint32_t jc_body_create(jc_world* world, const jc_body_settings* settings) {
    if (!settings->shape) {
        fail("a body needs a shape");
        return JC_NO_BODY;
    }
    if (settings->layer >= world->layers.layer_count) {
        fail("the body's layer isn't one of the world's layers");
        return JC_NO_BODY;
    }
    const Shape* shape = shape_of(settings->shape);
    EMotionType motion = motion_of(settings->motion);
    if (motion == EMotionType::Dynamic && shape->MustBeStatic()) {
        fail("this shape (a mesh, height field or plane) can only be used by static and kinematic bodies");
        return JC_NO_BODY;
    }
    BodyCreationSettings body(shape, rvec(settings->position), quat(settings->rotation), motion,
        ObjectLayer(settings->layer));
    body.mLinearVelocity = vec(settings->linear_velocity);
    body.mAngularVelocity = vec(settings->angular_velocity);
    body.mUserData = settings->user_data;
    body.mFriction = settings->friction;
    body.mRestitution = settings->restitution;
    body.mLinearDamping = settings->linear_damping;
    body.mAngularDamping = settings->angular_damping;
    body.mGravityFactor = settings->gravity_factor;
    body.mIsSensor = settings->sensor != 0;
    body.mAllowSleeping = settings->allow_sleeping != 0;
    body.mAllowDynamicOrKinematic = motion != EMotionType::Static;
    body.mMotionQuality = settings->quality == JC_QUALITY_LINEAR_CAST ? EMotionQuality::LinearCast
        : EMotionQuality::Discrete;
    Vec3 inertia_scale = vec(settings->inertia_scale);
    inertia_scale = Vec3::sSelect(inertia_scale, Vec3::sReplicate(1.0f), Vec3::sLessOrEqual(inertia_scale, Vec3::sZero()));
    bool scaled_inertia = motion == EMotionType::Dynamic && !inertia_scale.IsClose(Vec3::sReplicate(1.0f), 1.0e-12f);
    if (scaled_inertia) {
        // the shape's mass properties (scaled to the mass), the inertia scaled on both sides so it stays symmetric:
        // its diagonal is multiplied by the scale
        MassProperties properties = shape->GetMassProperties();
        if (settings->mass > 0.0f) properties.ScaleToMass(settings->mass);
        Mat44 root = Mat44::sScale(Vec3(std::sqrt(inertia_scale.GetX()), std::sqrt(inertia_scale.GetY()),
            std::sqrt(inertia_scale.GetZ())));
        properties.mInertia = root * properties.mInertia * root;
        properties.mInertia.SetColumn4(3, Vec4(0, 0, 0, 1));
        body.mOverrideMassProperties = EOverrideMassProperties::MassAndInertiaProvided;
        body.mMassPropertiesOverride = properties;
    } else if (settings->mass > 0.0f) {
        body.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
        body.mMassPropertiesOverride.mMass = settings->mass;
    }
    if (settings->group_filter != 0) {
        group_filter* filter = group_filter_of(world, settings->group_filter);
        if (!filter || settings->sub_group >= filter->sub_groups) {
            fail("the body's group filter or sub group doesn't exist");
            return JC_NO_BODY;
        }
        body.mCollisionGroup = CollisionGroup(filter->table, settings->group, settings->sub_group);
    }
    BodyInterface& body_interface = bodies(world);
    Body* made_body = body_interface.CreateBody(body);
    if (!made_body) {
        fail("the world has no room for more bodies (max_bodies)");
        return JC_NO_BODY;
    }
    body_interface.AddBody(made_body->GetID(), motion == EMotionType::Static ? EActivation::DontActivate
        : activation(settings->activate));
    return made_body->GetID().GetIndexAndSequenceNumber();
}

uint8_t jc_body_destroy(jc_world* world, uint32_t body) {
    if (!exists(world, body)) return 0;
    if (in_ragdoll(world, body)) {
        fail("the body is a part of a ragdoll: remove the ragdoll");
        return 0;
    }
    for (auto it = world->vehicles.begin(); it != world->vehicles.end();) {
        if (it->second.body == body) {
            remove_vehicle(world, it++);
        } else {
            ++it;
        }
    }
    for (auto it = world->joints.begin(); it != world->joints.end();) {
        if (it->second.body_a == body || it->second.body_b == body) {
            world->system->RemoveConstraint(it->second.constraint);
            uint32_t other = it->second.body_a == body ? it->second.body_b : it->second.body_a;
            if (exists(world, other)) bodies(world).ActivateBody(id_of(other));
            it = world->joints.erase(it);
        } else {
            ++it;
        }
    }
    BodyInterface& body_interface = bodies(world);
    body_interface.RemoveBody(id_of(body));
    body_interface.DestroyBody(id_of(body));
    return 1;
}

uint8_t jc_body_exists(jc_world* world, uint32_t body) { return exists(world, body) ? 1 : 0; }

uint8_t jc_body_transform(jc_world* world, uint32_t body, jc_rvec3* position, jc_quat* rotation) {
    return read_body(world, body, [&](const Body& b) {
        *position = rout(b.GetPosition());
        *rotation = out(b.GetRotation());
    });
}

uint8_t jc_body_velocity(jc_world* world, uint32_t body, jc_vec3* linear, jc_vec3* angular) {
    return read_body(world, body, [&](const Body& b) {
        *linear = out(b.GetLinearVelocity());
        *angular = out(b.GetAngularVelocity());
    });
}

uint8_t jc_body_center_of_mass(jc_world* world, uint32_t body, jc_rvec3* position) {
    return read_body(world, body, [&](const Body& b) { *position = rout(b.GetCenterOfMassPosition()); });
}

uint8_t jc_body_mass(jc_world* world, uint32_t body, float* mass) {
    return read_body(world, body, [&](const Body& b) {
        const MotionProperties* motion = b.GetMotionPropertiesUnchecked();
        float inverse = b.IsDynamic() && motion ? motion->GetInverseMassUnchecked() : 0.0f;
        *mass = inverse > 0.0f ? 1.0f / inverse : 0.0f;
    });
}

uint8_t jc_body_point_velocity(jc_world* world, uint32_t body, jc_rvec3 at, jc_vec3* velocity) {
    return read_body(world, body, [&](const Body& b) { *velocity = out(b.GetPointVelocity(rvec(at))); });
}

uint8_t jc_body_user_data(jc_world* world, uint32_t body, uint64_t* user_data) {
    return read_body(world, body, [&](const Body& b) { *user_data = b.GetUserData(); });
}

uint8_t jc_body_motion(jc_world* world, uint32_t body, uint8_t* motion) {
    return read_body(world, body, [&](const Body& b) {
        EMotionType type = b.GetMotionType();
        *motion = type == EMotionType::Dynamic ? JC_MOTION_DYNAMIC
            : type == EMotionType::Kinematic ? JC_MOTION_KINEMATIC : JC_MOTION_STATIC;
    });
}

uint8_t jc_body_layer(jc_world* world, uint32_t body, uint16_t* layer) {
    return read_body(world, body, [&](const Body& b) { *layer = uint16_t(b.GetObjectLayer()); });
}

uint8_t jc_body_is_active(jc_world* world, uint32_t body, uint8_t* active) {
    return read_body(world, body, [&](const Body& b) { *active = b.IsActive() ? 1 : 0; });
}

uint8_t jc_body_set_transform(jc_world* world, uint32_t body, jc_rvec3 position, jc_quat rotation, uint8_t activate) {
    if (!exists(world, body)) return 0;
    bodies(world).SetPositionAndRotation(id_of(body), rvec(position), quat(rotation), activation(activate));
    return 1;
}

uint8_t jc_body_set_velocity(jc_world* world, uint32_t body, jc_vec3 linear, jc_vec3 angular) {
    if (!exists(world, body)) return 0;
    bodies(world).SetLinearAndAngularVelocity(id_of(body), vec(linear), vec(angular));
    return 1;
}

uint8_t jc_body_move_kinematic(jc_world* world, uint32_t body, jc_rvec3 position, jc_quat rotation, float seconds) {
    if (!exists(world, body)) return 0;
    bodies(world).MoveKinematic(id_of(body), rvec(position), quat(rotation), seconds);
    return 1;
}

uint8_t jc_body_add_force(jc_world* world, uint32_t body, jc_vec3 force) {
    if (!exists(world, body)) return 0;
    bodies(world).AddForce(id_of(body), vec(force));
    return 1;
}

uint8_t jc_body_add_force_at(jc_world* world, uint32_t body, jc_vec3 force, jc_rvec3 point) {
    if (!exists(world, body)) return 0;
    bodies(world).AddForce(id_of(body), vec(force), rvec(point));
    return 1;
}

uint8_t jc_body_add_torque(jc_world* world, uint32_t body, jc_vec3 torque) {
    if (!exists(world, body)) return 0;
    bodies(world).AddTorque(id_of(body), vec(torque));
    return 1;
}

uint8_t jc_body_add_impulse(jc_world* world, uint32_t body, jc_vec3 impulse) {
    if (!exists(world, body)) return 0;
    bodies(world).AddImpulse(id_of(body), vec(impulse));
    return 1;
}

uint8_t jc_body_add_impulse_at(jc_world* world, uint32_t body, jc_vec3 impulse, jc_rvec3 point) {
    if (!exists(world, body)) return 0;
    bodies(world).AddImpulse(id_of(body), vec(impulse), rvec(point));
    return 1;
}

uint8_t jc_body_add_angular_impulse(jc_world* world, uint32_t body, jc_vec3 impulse) {
    if (!exists(world, body)) return 0;
    bodies(world).AddAngularImpulse(id_of(body), vec(impulse));
    return 1;
}

uint8_t jc_body_activate(jc_world* world, uint32_t body) {
    if (!exists(world, body)) return 0;
    bodies(world).ActivateBody(id_of(body));
    return 1;
}

uint8_t jc_body_deactivate(jc_world* world, uint32_t body) {
    if (!exists(world, body)) return 0;
    bodies(world).DeactivateBody(id_of(body));
    return 1;
}

uint8_t jc_body_set_motion(jc_world* world, uint32_t body, uint8_t motion, uint8_t activate) {
    bool allowed = false;
    if (!read_body(world, body, [&](const Body& b) { allowed = b.CanBeKinematicOrDynamic(); })) return 0;
    if (!allowed && motion != JC_MOTION_STATIC) {
        fail("a body made static can't become kinematic or dynamic");
        return 0;
    }
    bodies(world).SetMotionType(id_of(body), motion_of(motion), activation(activate));
    return 1;
}

uint8_t jc_body_set_shape(jc_world* world, uint32_t body, const jc_shape* shape, uint8_t update_mass,
    uint8_t activate) {

    if (!exists(world, body)) return 0;
    bodies(world).SetShape(id_of(body), shape_of(shape), update_mass != 0, activation(activate));
    return 1;
}

uint8_t jc_body_set_layer(jc_world* world, uint32_t body, uint16_t layer) {
    if (layer >= world->layers.layer_count || !exists(world, body)) return 0;
    bodies(world).SetObjectLayer(id_of(body), ObjectLayer(layer));
    return 1;
}

uint8_t jc_body_set_friction(jc_world* world, uint32_t body, float friction) {
    return with_body(world, body, [&](Body& b) { b.SetFriction(friction); });
}

uint8_t jc_body_set_restitution(jc_world* world, uint32_t body, float restitution) {
    return with_body(world, body, [&](Body& b) { b.SetRestitution(restitution); });
}

uint8_t jc_body_set_gravity_factor(jc_world* world, uint32_t body, float factor) {
    if (!exists(world, body)) return 0;
    bodies(world).SetGravityFactor(id_of(body), factor);
    return 1;
}

uint8_t jc_body_set_user_data(jc_world* world, uint32_t body, uint64_t user_data) {
    return with_body(world, body, [&](Body& b) { b.SetUserData(user_data); });
}

uint8_t jc_body_set_group(jc_world* world, uint32_t body, uint32_t filter_id, uint32_t group, uint32_t sub_group) {
    CollisionGroup c;
    if (filter_id != 0) {
        group_filter* filter = group_filter_of(world, filter_id);
        if (!filter || sub_group >= filter->sub_groups) {
            fail("the group filter or sub group doesn't exist");
            return 0;
        }
        c = CollisionGroup(filter->table, group, sub_group);
    }
    return with_body(world, body, [&](Body& b) { b.SetCollisionGroup(c); });
}

size_t jc_bodies_transforms(jc_world* world, const uint32_t* list, size_t count, jc_rvec3* positions,
    jc_quat* rotations) {

    size_t found = 0;
    const BodyLockInterfaceNoLock& no_lock = world->system->GetBodyLockInterfaceNoLock();
    for (size_t i = 0; i < count; ++i) {
        const Body* body = list[i] == JC_NO_BODY ? nullptr : no_lock.TryGetBody(id_of(list[i]));
        if (body && body->IsInBroadPhase()) {
            positions[i] = rout(body->GetPosition());
            rotations[i] = out(body->GetRotation());
            ++found;
        } else {
            positions[i] = jc_rvec3{ 0, 0, 0 };
            rotations[i] = jc_quat{ 0.0f, 0.0f, 0.0f, 1.0f };
        }
    }
    return found;
}

// ---- contacts ------------------------------------------------------------------------------------------------------

const jc_contact* jc_world_contacts(const jc_world* world, size_t* count) {
    *count = world->contacts.size();
    return world->contacts.data();
}

// ---- queries -------------------------------------------------------------------------------------------------------

uint8_t jc_world_cast_ray(jc_world* world, jc_rvec3 origin, jc_vec3 direction, uint64_t layers, uint32_t ignore,
    jc_ray_hit* hit) {

    RRayCast ray{ rvec(origin), vec(direction) };
    RayCastResult result;
    broadphase_mask_filter broadphase(world->layers.broadphase_mask(layers));
    layer_mask_filter object(layers);
    ignore_filter body(ignore);
    if (!world->system->GetNarrowPhaseQuery().CastRay(ray, result, broadphase, object, body)) return 0;
    RVec3 point = ray.GetPointOnRay(result.mFraction);
    hit->body = result.mBodyID.GetIndexAndSequenceNumber();
    hit->fraction = result.mFraction;
    hit->point = rout(point);
    hit->normal = jc_vec3{ 0.0f, 0.0f, 0.0f };
    read_body(world, hit->body, [&](const Body& b) {
        hit->normal = out(b.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
    });
    return 1;
}

size_t jc_world_cast_ray_all(jc_world* world, jc_rvec3 origin, jc_vec3 direction, uint64_t layers, uint32_t ignore,
    jc_ray_hit* hits, size_t max) {

    RRayCast ray{ rvec(origin), vec(direction) };
    RayCastSettings settings;
    AllHitCollisionCollector<CastRayCollector> collector;
    broadphase_mask_filter broadphase(world->layers.broadphase_mask(layers));
    layer_mask_filter object(layers);
    ignore_filter body(ignore);
    world->system->GetNarrowPhaseQuery().CastRay(ray, settings, collector, broadphase, object, body);
    collector.Sort();
    size_t count = 0;
    std::vector<uint32_t> seen;
    for (const RayCastResult& result : collector.mHits) {
        if (count == max) break;
        uint32_t id = result.mBodyID.GetIndexAndSequenceNumber();
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) continue;   // the nearest hit per body
        seen.push_back(id);
        RVec3 point = ray.GetPointOnRay(result.mFraction);
        jc_ray_hit& hit = hits[count++];
        hit.body = id;
        hit.fraction = result.mFraction;
        hit.point = rout(point);
        hit.normal = jc_vec3{ 0.0f, 0.0f, 0.0f };
        read_body(world, id, [&](const Body& b) {
            hit.normal = out(b.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
        });
    }
    return count;
}

size_t jc_world_overlap(jc_world* world, const jc_shape* shape, jc_rvec3 position, jc_quat rotation, uint64_t layers,
    uint32_t ignore, uint32_t* list, size_t max) {

    const Shape* s = shape_of(shape);
    RMat44 transform = RMat44::sRotationTranslation(quat(rotation), rvec(position))
        .PreTranslated(s->GetCenterOfMass());
    CollideShapeSettings settings;
    AllHitCollisionCollector<CollideShapeCollector> collector;
    broadphase_mask_filter broadphase(world->layers.broadphase_mask(layers));
    layer_mask_filter object(layers);
    ignore_filter body(ignore);
    world->system->GetNarrowPhaseQuery().CollideShape(s, Vec3::sOne(), transform, settings, rvec(position), collector,
        broadphase, object, body);
    size_t count = 0;
    for (const CollideShapeResult& result : collector.mHits) {
        uint32_t id = result.mBodyID2.GetIndexAndSequenceNumber();
        if (std::find(list, list + count, id) != list + count) continue;
        if (count == max) break;
        list[count++] = id;
    }
    std::sort(list, list + count);
    return count;
}

size_t jc_world_overlap_bounds(jc_world* world, jc_vec3 min, jc_vec3 max, uint64_t layers, uint32_t* list,
    size_t max_bodies) {

    AllHitCollisionCollector<CollideShapeBodyCollector> collector;
    broadphase_mask_filter broadphase(world->layers.broadphase_mask(layers));
    layer_mask_filter object(layers);
    world->system->GetBroadPhaseQuery().CollideAABox(AABox(vec(min), vec(max)), collector, broadphase, object);
    size_t count = 0;
    for (const BodyID& id : collector.mHits) {
        if (count == max_bodies) break;
        list[count++] = id.GetIndexAndSequenceNumber();
    }
    std::sort(list, list + count);
    return count;
}

uint8_t jc_world_cast_shape(jc_world* world, const jc_shape* shape, jc_rvec3 position, jc_quat rotation,
    jc_vec3 direction, uint64_t layers, uint32_t ignore, jc_ray_hit* hit) {

    const Shape* s = shape_of(shape);
    RMat44 transform = RMat44::sRotationTranslation(quat(rotation), rvec(position));
    RShapeCast cast = RShapeCast::sFromWorldTransform(s, Vec3::sOne(), transform, vec(direction));
    ShapeCastSettings settings;
    ClosestHitCollisionCollector<CastShapeCollector> collector;
    broadphase_mask_filter broadphase(world->layers.broadphase_mask(layers));
    layer_mask_filter object(layers);
    ignore_filter body(ignore);
    // results are relative to the base offset: the start, so they stay precise far from the origin
    RVec3 base = rvec(position);
    world->system->GetNarrowPhaseQuery().CastShape(cast, settings, base, collector, broadphase, object, body);
    if (!collector.HadHit()) return 0;
    const ShapeCastResult& result = collector.mHit;
    hit->body = result.mBodyID2.GetIndexAndSequenceNumber();
    hit->fraction = result.mFraction;
    hit->point = rout(base + result.mContactPointOn2);
    hit->normal = out(-result.mPenetrationAxis.NormalizedOr(Vec3::sZero()));
    return 1;
}

// ---- constraints ---------------------------------------------------------------------------------------------------

uint32_t jc_joint_create(jc_world* world, const jc_joint_settings* settings) {
    Ref<TwoBodyConstraintSettings> made_settings;
    Vec3 axis = vec(settings->axis).NormalizedOr(Vec3::sAxisY());
    switch (settings->kind) {
        case JC_JOINT_FIXED: {
            Ref<FixedConstraintSettings> s = new FixedConstraintSettings();
            s->mAutoDetectPoint = true;
            made_settings = s;
            break;
        }
        case JC_JOINT_POINT: {
            Ref<PointConstraintSettings> s = new PointConstraintSettings();
            s->mPoint1 = s->mPoint2 = rvec(settings->point);
            made_settings = s;
            break;
        }
        case JC_JOINT_HINGE: {
            Ref<HingeConstraintSettings> s = new HingeConstraintSettings();
            s->mPoint1 = s->mPoint2 = rvec(settings->point);
            s->mHingeAxis1 = s->mHingeAxis2 = axis;
            s->mNormalAxis1 = s->mNormalAxis2 = axis.GetNormalizedPerpendicular();
            if (settings->limited) {
                s->mLimitsMin = settings->min;
                s->mLimitsMax = settings->max;
            }
            made_settings = s;
            break;
        }
        case JC_JOINT_SLIDER: {
            Ref<SliderConstraintSettings> s = new SliderConstraintSettings();
            s->mAutoDetectPoint = true;
            s->SetSliderAxis(axis);
            if (settings->limited) {
                s->mLimitsMin = settings->min;
                s->mLimitsMax = settings->max;
            }
            made_settings = s;
            break;
        }
        case JC_JOINT_DISTANCE: {
            Ref<DistanceConstraintSettings> s = new DistanceConstraintSettings();
            s->mPoint1 = rvec(settings->point);
            s->mPoint2 = rvec(settings->point_b);
            s->mMinDistance = settings->min;
            s->mMaxDistance = settings->max;
            if (settings->spring_frequency > 0.0f) {
                s->mLimitsSpringSettings = SpringSettings(ESpringMode::FrequencyAndDamping, settings->spring_frequency,
                    settings->spring_damping);
            }
            made_settings = s;
            break;
        }
        default:
            fail("unknown joint kind");
            return 0;
    }
    Ref<TwoBodyConstraint> constraint;
    if (settings->body_b == JC_NO_BODY) {
        BodyLockWrite lock(world->system->GetBodyLockInterface(), id_of(settings->body_a));
        if (!lock.Succeeded()) {
            fail("the joint's body isn't in the world");
            return 0;
        }
        constraint = made_settings->Create(lock.GetBody(), Body::sFixedToWorld);
    } else {
        BodyID ids[2] = { id_of(settings->body_a), id_of(settings->body_b) };
        BodyLockMultiWrite lock(world->system->GetBodyLockInterface(), ids, 2);
        Body* a = lock.GetBody(0);
        Body* b = lock.GetBody(1);
        if (!a || !b) {
            fail("a body of the joint isn't in the world");
            return 0;
        }
        constraint = made_settings->Create(*a, *b);
    }
    world->system->AddConstraint(constraint);
    uint32_t id = world->next_joint++;
    world->joints.emplace(id, joint{ constraint, settings->body_a, settings->body_b });
    bodies(world).ActivateBody(id_of(settings->body_a));
    if (settings->body_b != JC_NO_BODY) bodies(world).ActivateBody(id_of(settings->body_b));
    return id;
}

uint8_t jc_joint_destroy(jc_world* world, uint32_t id) {
    auto it = world->joints.find(id);
    if (it == world->joints.end()) return 0;
    world->system->RemoveConstraint(it->second.constraint);
    // what the joint held may be asleep: it falls or swings now
    if (exists(world, it->second.body_a)) bodies(world).ActivateBody(id_of(it->second.body_a));
    if (exists(world, it->second.body_b)) bodies(world).ActivateBody(id_of(it->second.body_b));
    world->joints.erase(it);
    return 1;
}

uint8_t jc_joint_set_enabled(jc_world* world, uint32_t id, uint8_t enabled) {
    auto it = world->joints.find(id);
    if (it == world->joints.end()) return 0;
    it->second.constraint->SetEnabled(enabled != 0);
    bodies(world).ActivateBody(id_of(it->second.body_a));
    if (it->second.body_b != JC_NO_BODY) bodies(world).ActivateBody(id_of(it->second.body_b));
    return 1;
}

// ---- characters ----------------------------------------------------------------------------------------------------

uint32_t jc_character_create(jc_world* world, const jc_character_settings* settings) {
    if (!settings->shape) {
        fail("a character needs a shape");
        return 0;
    }
    if (settings->layer >= world->layers.layer_count) {
        fail("the character's layer isn't one of the world's layers");
        return 0;
    }
    Ref<CharacterVirtualSettings> s = new CharacterVirtualSettings();
    s->mShape = shape_of(settings->shape);
    s->mUp = vec(settings->up).NormalizedOr(Vec3::sAxisY());
    s->mMaxSlopeAngle = settings->max_slope;
    s->mMass = settings->mass;
    s->mMaxStrength = settings->max_strength;
    s->mCharacterPadding = settings->padding;
    // the bottom sphere of the shape is the supporting part: contacts above it don't hold the character up
    s->mSupportingVolume = Plane(s->mUp, -shape_of(settings->shape)->GetLocalBounds().GetExtent().GetY() * 0.6f);
    Ref<CharacterVirtual> made_character = new CharacterVirtual(s, rvec(settings->position),
        quat(settings->rotation), 0, world->system);
    uint32_t id = world->next_character++;
    world->characters.emplace(id, character{ made_character, settings->layer, settings->step_up,
        settings->stick_down, settings->padding });
    return id;
}

uint8_t jc_character_destroy(jc_world* world, uint32_t id) { return world->characters.erase(id) ? 1 : 0; }

uint8_t jc_character_exists(jc_world* world, uint32_t id) { return character_of(world, id) ? 1 : 0; }

uint8_t jc_character_update(jc_world* world, uint32_t id, float seconds) {
    character* c = character_of(world, id);
    if (!c) return 0;
    CharacterVirtual& v = *c->virtual_character;
    CharacterVirtual::ExtendedUpdateSettings settings;
    settings.mStickToFloorStepDown = -v.GetUp() * c->stick_down;
    settings.mWalkStairsStepUp = v.GetUp() * c->step_up;
    PhysicsSystem& system = *world->system;
    v.ExtendedUpdate(seconds, system.GetGravity(), settings,
        system.GetDefaultBroadPhaseLayerFilter(ObjectLayer(c->layer)),
        system.GetDefaultLayerFilter(ObjectLayer(c->layer)), BodyFilter(), ShapeFilter(), *world->temp);
    return 1;
}

uint8_t jc_character_set_velocity(jc_world* world, uint32_t id, jc_vec3 velocity) {
    character* c = character_of(world, id);
    if (!c) return 0;
    c->virtual_character->SetLinearVelocity(vec(velocity));
    return 1;
}

uint8_t jc_character_velocity(jc_world* world, uint32_t id, jc_vec3* velocity) {
    character* c = character_of(world, id);
    if (!c) return 0;
    *velocity = out(c->virtual_character->GetLinearVelocity());
    return 1;
}

uint8_t jc_character_set_transform(jc_world* world, uint32_t id, jc_rvec3 position, jc_quat rotation) {
    character* c = character_of(world, id);
    if (!c) return 0;
    c->virtual_character->SetPosition(rvec(position));
    c->virtual_character->SetRotation(quat(rotation));
    return 1;
}

uint8_t jc_character_transform(jc_world* world, uint32_t id, jc_rvec3* position, jc_quat* rotation) {
    character* c = character_of(world, id);
    if (!c) return 0;
    *position = rout(c->virtual_character->GetPosition());
    *rotation = out(c->virtual_character->GetRotation());
    return 1;
}

uint8_t jc_character_ground(jc_world* world, uint32_t id, uint8_t* state, jc_vec3* normal, jc_vec3* velocity,
    uint32_t* body) {

    character* c = character_of(world, id);
    if (!c) return 0;
    CharacterVirtual& v = *c->virtual_character;
    switch (v.GetGroundState()) {
        case CharacterBase::EGroundState::OnGround:       *state = JC_GROUND_ON_GROUND; break;
        case CharacterBase::EGroundState::OnSteepGround:  *state = JC_GROUND_ON_STEEP_GROUND; break;
        case CharacterBase::EGroundState::NotSupported:   *state = JC_GROUND_NOT_SUPPORTED; break;
        default:                                          *state = JC_GROUND_IN_AIR; break;
    }
    *normal = out(v.GetGroundNormal());
    *velocity = out(v.GetGroundVelocity());
    *body = v.GetGroundBodyID().IsInvalid() ? JC_NO_BODY : v.GetGroundBodyID().GetIndexAndSequenceNumber();
    return 1;
}

uint8_t jc_character_set_shape(jc_world* world, uint32_t id, const jc_shape* shape) {
    character* c = character_of(world, id);
    if (!c) return 0;
    PhysicsSystem& system = *world->system;
    return c->virtual_character->SetShape(shape_of(shape), 1.5f * c->padding,
        system.GetDefaultBroadPhaseLayerFilter(ObjectLayer(c->layer)),
        system.GetDefaultLayerFilter(ObjectLayer(c->layer)), BodyFilter(), ShapeFilter(), *world->temp) ? 1 : 0;
}


// ---- jobs -----------------------------------------------------------------------------------------------------------

void jc_job_run(jc_job* job) { external_jobs::run(job); }

// ---- collision groups -----------------------------------------------------------------------------------------------

uint32_t jc_group_filter_create(jc_world* world, uint32_t sub_groups) {
    if (sub_groups == 0) {
        fail("a group filter needs at least one sub group");
        return 0;
    }
    group_filter filter;
    filter.table = new GroupFilterTable(sub_groups);
    filter.sub_groups = sub_groups;
    world->group_filters.push_back(filter);
    return uint32_t(world->group_filters.size());
}

uint8_t jc_group_filter_set(jc_world* world, uint32_t id, uint32_t a, uint32_t b, uint8_t collide) {
    group_filter* filter = group_filter_of(world, id);
    if (!filter || a >= filter->sub_groups || b >= filter->sub_groups || a == b) {
        fail("the group filter or its sub groups don't exist (or are the same)");
        return 0;
    }
    if (collide) {
        filter->table->EnableCollision(a, b);
    } else {
        filter->table->DisableCollision(a, b);
    }
    return 1;
}

// ---- state ----------------------------------------------------------------------------------------------------------

const uint8_t* jc_world_save_state(jc_world* world, size_t* size) {
    StateRecorderImpl recorder;
    world->system->SaveState(recorder);
    for (auto& [id, c] : world->characters) c.virtual_character->SaveState(recorder);
    world->saved = recorder.GetData();
    *size = world->saved.size();
    return reinterpret_cast<const uint8_t*>(world->saved.data());
}

uint8_t jc_world_restore_state(jc_world* world, const uint8_t* data, size_t size) {
    StateRecorderImpl recorder;
    recorder.WriteBytes(data, size);
    recorder.Rewind();
    if (!world->system->RestoreState(recorder)) {
        fail("the state doesn't fit this world (other bodies or joints)");
        return 0;
    }
    for (auto& [id, c] : world->characters) c.virtual_character->RestoreState(recorder);
    bool read_well = !recorder.IsFailed();
    uint8_t past_the_end = 0;
    recorder.ReadBytes(&past_the_end, 1);       // the stream's end is only seen by reading past it
    if (!read_well || !recorder.IsEOF()) {
        fail("the state doesn't fit this world (other characters, or not a saved state)");
        return 0;
    }
    return 1;
}

// ---- debug drawing --------------------------------------------------------------------------------------------------

void jc_world_debug_draw(jc_world* world, uint32_t flags, jc_rvec3 camera) {
    std::lock_guard<std::mutex> lock(debug_mutex);
    if (!debug_renderer) debug_renderer = new debug_collector();
    world->debug_lines.clear();
    world->debug_triangles.clear();
    debug_renderer->lines = &world->debug_lines;
    debug_renderer->triangles = &world->debug_triangles;
    debug_renderer->SetCameraPos(rvec(camera));
    BodyManager::DrawSettings settings;
    settings.mDrawShape = (flags & JC_DRAW_SHAPES) != 0;
    settings.mDrawShapeWireframe = (flags & JC_DRAW_WIREFRAME) != 0;
    settings.mDrawBoundingBox = (flags & JC_DRAW_BOUNDS) != 0;
    settings.mDrawCenterOfMassTransform = (flags & JC_DRAW_CENTER_OF_MASS) != 0;
    settings.mDrawVelocity = (flags & JC_DRAW_VELOCITY) != 0;
    settings.mDrawSoftBodyVertices = (flags & JC_DRAW_SOFT_BODIES) != 0;
    settings.mDrawSoftBodyEdgeConstraints = (flags & JC_DRAW_SOFT_BODIES) != 0;
    world->system->DrawBodies(settings, debug_renderer);
    if (flags & JC_DRAW_CONSTRAINTS) world->system->DrawConstraints(debug_renderer);
    if (flags & JC_DRAW_CONSTRAINT_LIMITS) world->system->DrawConstraintLimits(debug_renderer);
    debug_renderer->NextFrame();
    debug_renderer->lines = nullptr;
    debug_renderer->triangles = nullptr;
}

const jc_debug_line* jc_world_debug_lines(const jc_world* world, size_t* count) {
    *count = world->debug_lines.size();
    return world->debug_lines.data();
}

const jc_debug_triangle* jc_world_debug_triangles(const jc_world* world, size_t* count) {
    *count = world->debug_triangles.size();
    return world->debug_triangles.data();
}

// ---- soft bodies ----------------------------------------------------------------------------------------------------

uint32_t jc_soft_body_create(jc_world* world, const jc_soft_body_settings* settings) {
    if (settings->vertex_count == 0 || settings->index_count == 0 || settings->index_count % 3 != 0) {
        fail("a soft body needs vertices and three indices per triangle");
        return JC_NO_BODY;
    }
    if (settings->layer >= world->layers.layer_count) {
        fail("the soft body's layer isn't one of the world's layers");
        return JC_NO_BODY;
    }
    float inverse_mass = settings->vertex_mass > 0.0f ? 1.0f / settings->vertex_mass : 1.0f;
    Ref<SoftBodySharedSettings> shared = new SoftBodySharedSettings();
    for (size_t i = 0; i < settings->vertex_count; ++i) {
        const jc_vec3& v = settings->vertices[i];
        shared->mVertices.push_back(SoftBodySharedSettings::Vertex(Float3(v.x, v.y, v.z), Float3(0, 0, 0),
            inverse_mass));
    }
    for (size_t i = 0; i < settings->pinned_count; ++i) {
        if (settings->pinned[i] >= settings->vertex_count) {
            fail("a pinned vertex is past the last vertex");
            return JC_NO_BODY;
        }
        shared->mVertices[settings->pinned[i]].mInvMass = 0.0f;
    }
    for (size_t i = 0; i < settings->index_count; i += 3) {
        uint32_t a = settings->indices[i];
        uint32_t b = settings->indices[i + 1];
        uint32_t c = settings->indices[i + 2];
        if (a >= settings->vertex_count || b >= settings->vertex_count || c >= settings->vertex_count) {
            fail("a soft body index is past the last vertex");
            return JC_NO_BODY;
        }
        shared->AddFace(SoftBodySharedSettings::Face(a, b, c));
    }
    bool bends = settings->bend_compliance >= 0.0f;
    SoftBodySharedSettings::VertexAttributes attributes(settings->compliance, settings->compliance,
        bends ? settings->bend_compliance : FLT_MAX);
    shared->CreateConstraints(&attributes, 1, bends ? SoftBodySharedSettings::EBendType::Distance
        : SoftBodySharedSettings::EBendType::None);
    shared->Optimize();
    SoftBodyCreationSettings body(shared, rvec(settings->position), quat(settings->rotation),
        ObjectLayer(settings->layer));
    body.mUserData = settings->user_data;
    body.mPressure = settings->pressure;
    body.mFriction = settings->friction;
    body.mRestitution = settings->restitution;
    body.mLinearDamping = settings->linear_damping;
    body.mGravityFactor = settings->gravity_factor;
    body.mNumIterations = std::max(settings->iterations, 1u);
    BodyID id = bodies(world).CreateAndAddSoftBody(body, EActivation::Activate);
    if (id.IsInvalid()) {
        fail("the world has no room for more bodies (max_bodies)");
        return JC_NO_BODY;
    }
    return id.GetIndexAndSequenceNumber();
}

size_t jc_soft_body_vertices(jc_world* world, uint32_t body, jc_rvec3* out, size_t max) {
    size_t count = 0;
    read_body(world, body, [&](const Body& b) {
        if (!b.IsSoftBody()) return;
        const SoftBodyMotionProperties* motion = static_cast<const SoftBodyMotionProperties*>(
            b.GetMotionPropertiesUnchecked());
        RMat44 transform = b.GetCenterOfMassTransform();
        const Array<SoftBodyVertex>& vertices = motion->GetVertices();
        count = vertices.size();
        for (size_t i = 0; i < count && i < max; ++i) {
            RVec3 p = transform * vertices[i].mPosition;
            out[i] = rout(p);
        }
    });
    return count;
}

// ---- vehicles -------------------------------------------------------------------------------------------------------

uint32_t jc_vehicle_create(jc_world* world, const jc_vehicle_settings* settings) {
    if (settings->wheel_count == 0) {
        fail("a vehicle needs wheels");
        return 0;
    }
    uint8_t motion = 0;
    if (!jc_body_motion(world, settings->body, &motion) || motion != JC_MOTION_DYNAMIC) {
        fail("a vehicle's body is a dynamic body of the world");
        return 0;
    }
    VehicleConstraintSettings vehicle_settings;
    vehicle_settings.mUp = vec(settings->up).NormalizedOr(Vec3::sAxisY());
    vehicle_settings.mForward = vec(settings->forward).NormalizedOr(Vec3::sAxisZ());
    vehicle_settings.mMaxPitchRollAngle = settings->max_pitch_roll > 0.0f ? settings->max_pitch_roll : JPH_PI;
    Ref<WheeledVehicleControllerSettings> controller = new WheeledVehicleControllerSettings();
    controller->mEngine.mMaxTorque = settings->engine_torque;
    if (settings->min_rpm > 0.0f) controller->mEngine.mMinRPM = settings->min_rpm;
    if (settings->max_rpm > 0.0f) controller->mEngine.mMaxRPM = settings->max_rpm;
    int waiting = -1;      // a driven wheel without its pair yet
    for (size_t i = 0; i < settings->wheel_count; ++i) {
        const jc_wheel_settings& w = settings->wheels[i];
        Ref<WheelSettingsWV> wheel = new WheelSettingsWV();
        wheel->mPosition = vec(w.position);
        wheel->mSuspensionDirection = -vehicle_settings.mUp;
        wheel->mSteeringAxis = vehicle_settings.mUp;
        wheel->mWheelUp = vehicle_settings.mUp;
        wheel->mWheelForward = vehicle_settings.mForward;
        wheel->mRadius = w.radius;
        wheel->mWidth = w.width;
        wheel->mSuspensionMinLength = w.suspension_min;
        wheel->mSuspensionMaxLength = w.suspension_max;
        if (w.suspension_frequency > 0.0f) wheel->mSuspensionSpring.mFrequency = w.suspension_frequency;
        if (w.suspension_damping > 0.0f) wheel->mSuspensionSpring.mDamping = w.suspension_damping;
        wheel->mMaxSteerAngle = w.max_steer;
        wheel->mMaxBrakeTorque = w.max_brake_torque;
        wheel->mMaxHandBrakeTorque = w.max_hand_brake_torque;
        vehicle_settings.mWheels.push_back(Ref<WheelSettings>(wheel.GetPtr()));
        if (w.driven) {
            if (waiting < 0) {
                waiting = int(i);
            } else {
                VehicleDifferentialSettings differential;
                differential.mLeftWheel = waiting;
                differential.mRightWheel = int(i);
                controller->mDifferentials.push_back(differential);
                waiting = -1;
            }
        }
    }
    if (waiting >= 0) {
        VehicleDifferentialSettings differential;
        differential.mLeftWheel = waiting;
        controller->mDifferentials.push_back(differential);
    }
    for (VehicleDifferentialSettings& d : controller->mDifferentials) {
        d.mEngineTorqueRatio = 1.0f / float(controller->mDifferentials.size());
    }
    vehicle_settings.mController = controller;
    Ref<VehicleConstraint> constraint;
    {
        BodyLockWrite lock(world->system->GetBodyLockInterface(), id_of(settings->body));
        constraint = new VehicleConstraint(lock.GetBody(), vehicle_settings);
    }
    constraint->SetVehicleCollisionTester(new VehicleCollisionTesterCastCylinder(ObjectLayer(settings->layer)));
    world->system->AddConstraint(constraint);
    world->system->AddStepListener(constraint);
    uint32_t id = world->next_vehicle++;
    world->vehicles.emplace(id, vehicle{ constraint, settings->body });
    return id;
}

uint8_t jc_vehicle_destroy(jc_world* world, uint32_t id) {
    auto it = world->vehicles.find(id);
    if (it == world->vehicles.end()) return 0;
    remove_vehicle(world, it);
    return 1;
}

uint8_t jc_vehicle_set_input(jc_world* world, uint32_t id, float forward, float right, float brake,
    float hand_brake) {

    auto it = world->vehicles.find(id);
    if (it == world->vehicles.end()) return 0;
    static_cast<WheeledVehicleController*>(it->second.constraint->GetController())->SetDriverInput(forward, right,
        brake, hand_brake);
    if (forward != 0.0f || right != 0.0f || brake != 0.0f || hand_brake != 0.0f) {
        bodies(world).ActivateBody(id_of(it->second.body));
    }
    return 1;
}

size_t jc_vehicle_wheels(jc_world* world, uint32_t id, jc_rvec3* positions, jc_quat* rotations, size_t max) {
    auto it = world->vehicles.find(id);
    if (it == world->vehicles.end()) return 0;
    VehicleConstraint& constraint = *it->second.constraint;
    size_t count = constraint.GetWheels().size();
    for (size_t i = 0; i < count && i < max; ++i) {
        RMat44 transform = constraint.GetWheelWorldTransform(uint(i), Vec3::sAxisX(), Vec3::sAxisY());
        RVec3 p = transform.GetTranslation();
        positions[i] = rout(p);
        rotations[i] = out(transform.GetQuaternion());
    }
    return count;
}

uint8_t jc_vehicle_engine(jc_world* world, uint32_t id, float* rpm, int32_t* gear) {
    auto it = world->vehicles.find(id);
    if (it == world->vehicles.end()) return 0;
    const WheeledVehicleController* controller = static_cast<const WheeledVehicleController*>(
        it->second.constraint->GetController());
    *rpm = controller->GetEngine().GetCurrentRPM();
    *gear = controller->GetTransmission().GetCurrentGear();
    return 1;
}

// ---- ragdolls -------------------------------------------------------------------------------------------------------

uint32_t jc_ragdoll_create(jc_world* world, const jc_ragdoll_settings* settings) {
    if (settings->part_count == 0) {
        fail("a ragdoll needs parts");
        return 0;
    }
    if (settings->layer >= world->layers.layer_count) {
        fail("the ragdoll's layer isn't one of the world's layers");
        return 0;
    }
    Ref<Skeleton> skeleton = new Skeleton();
    Ref<RagdollSettings> ragdoll_settings = new RagdollSettings();
    ragdoll_settings->mSkeleton = skeleton;
    ragdoll_settings->mParts.resize(settings->part_count);
    for (size_t i = 0; i < settings->part_count; ++i) {
        const jc_ragdoll_part& part = settings->parts[i];
        if (!part.shape || part.parent >= int32_t(i) || part.parent < -1) {
            fail("a ragdoll part needs a shape and a parent before it (-1 for the root)");
            return 0;
        }
        skeleton->AddJoint(std::string("part") + std::to_string(i), part.parent);
        RagdollSettings::Part& p = ragdoll_settings->mParts[i];
        p.SetShape(shape_of(part.shape));
        p.mPosition = rvec(part.position);
        p.mRotation = quat(part.rotation);
        p.mMotionType = EMotionType::Dynamic;
        p.mObjectLayer = ObjectLayer(settings->layer);
        p.mUserData = settings->user_data;
        if (part.mass > 0.0f) {
            p.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
            p.mMassPropertiesOverride.mMass = part.mass;
        }
        if (part.parent >= 0) {
            Ref<SwingTwistConstraintSettings> joint_settings = new SwingTwistConstraintSettings();
            Vec3 twist = vec(part.twist_axis).NormalizedOr(Vec3::sAxisY());
            joint_settings->mPosition1 = joint_settings->mPosition2 = rvec(part.joint);
            joint_settings->mTwistAxis1 = joint_settings->mTwistAxis2 = twist;
            joint_settings->mPlaneAxis1 = joint_settings->mPlaneAxis2 = twist.GetNormalizedPerpendicular();
            joint_settings->mNormalHalfConeAngle = part.swing;
            joint_settings->mPlaneHalfConeAngle = part.swing;
            joint_settings->mTwistMinAngle = part.twist_min;
            joint_settings->mTwistMaxAngle = part.twist_max;
            p.mToParent = joint_settings;
        }
    }
    skeleton->CalculateParentJointIndices();
    if (!ragdoll_settings->Stabilize()) {
        fail("the ragdoll's parts don't make a stable ragdoll");
        return 0;
    }
    ragdoll_settings->DisableParentChildCollisions();
    ragdoll_settings->CalculateBodyIndexToConstraintIndex();
    ragdoll_settings->CalculateConstraintIndexToBodyIdxPair();
    uint32_t id = world->next_ragdoll++;
    Ref<Ragdoll> instance = ragdoll_settings->CreateRagdoll(CollisionGroup::GroupID(id), settings->user_data,
        world->system);
    if (!instance) {
        fail("the world has no room for the ragdoll's bodies (max_bodies)");
        return 0;
    }
    instance->AddToPhysicsSystem(EActivation::Activate);
    world->ragdolls.emplace(id, ragdoll{ instance });
    return id;
}

uint8_t jc_ragdoll_destroy(jc_world* world, uint32_t id) {
    auto it = world->ragdolls.find(id);
    if (it == world->ragdolls.end()) return 0;
    // the joints the game added on its bodies go first
    for (const BodyID& body : it->second.instance->GetBodyIDs()) {
        uint32_t b = body.GetIndexAndSequenceNumber();
        for (auto j = world->joints.begin(); j != world->joints.end();) {
            if (j->second.body_a == b || j->second.body_b == b) {
                world->system->RemoveConstraint(j->second.constraint);
                j = world->joints.erase(j);
            } else {
                ++j;
            }
        }
    }
    it->second.instance->RemoveFromPhysicsSystem();
    world->ragdolls.erase(it);
    return 1;
}

size_t jc_ragdoll_bodies(jc_world* world, uint32_t id, uint32_t* out, size_t max) {
    auto it = world->ragdolls.find(id);
    if (it == world->ragdolls.end()) return 0;
    const Array<BodyID>& ids = it->second.instance->GetBodyIDs();
    for (size_t i = 0; i < ids.size() && i < max; ++i) out[i] = ids[i].GetIndexAndSequenceNumber();
    return ids.size();
}

}

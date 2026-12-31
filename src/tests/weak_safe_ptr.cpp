#include "members.hpp"
#include "safeptr.hpp"
#include "stringw.hpp"
#include "tests.hpp"
#include "threading.hpp"

using Weak = weak_safe_ptr<Il2CppObject*>;
using Strong = safe_ptr<Il2CppObject*>;
static_assert(std::same_as<decltype(std::declval<Strong const&>().downgrade()), Weak>);
static_assert(std::convertible_to<Strong const&, Weak> && std::is_assignable_v<Weak&, Strong const&>);
static_assert(noexcept(std::declval<Weak&>().swap(std::declval<Weak&>())));
static_assert(std::same_as<decltype(std::declval<weak_safe_ptr<Il2CppObject*, true>>().lock()), safe_ptr<Il2CppObject*, true>>);
static_assert(std::is_nothrow_move_constructible_v<Weak> && std::is_nothrow_move_assignable_v<Weak>);

TEST(weak_safe_ptr_empty) {
    Weak empty;
    Strong strong;
    if (!empty.expired() || empty.matches(nullptr) || empty.lock().convert() || !Weak(nullptr).expired() || !strong.downgrade().expired()) {
        LOG_FAIL("weak_safe_ptr: empty and null handles must never resolve or match");
        return;
    }
    LOG_OK("weak_safe_ptr: empty and null handles");
}

TEST(weak_safe_ptr_identity) {
    i2c::functions::initialize();
    safe_ptr<StringW> first(StringW("same text"));
    safe_ptr<StringW> second(StringW("same text"));
    weak_safe_ptr<StringW> weak = first.ptr();
    if (!weak.matches(first.ptr()) || weak.matches(second.ptr()) || weak.matches(nullptr) || weak.lock().convert() != first.convert()) {
        LOG_FAIL("weak_safe_ptr: StringW identity must use the managed address, not string equality");
        return;
    }
    auto copy = weak;
    auto moved = std::move(copy);
    weak = second.downgrade();
    if (!copy.expired() || !moved.matches(first.ptr()) || !weak.matches(second.ptr())) {
        LOG_FAIL("weak_safe_ptr: copy, move or replacement lost the target");
        return;
    }
    weak = moved;
    moved.clear();
    moved.clear();
    if (!moved.expired() || !weak.matches(first.ptr())) {
        LOG_FAIL("weak_safe_ptr: clearing a copy invalidated the shared handle");
        return;
    }
    LOG_OK("weak_safe_ptr: wrapper identity, copy, move, reassignment and clear");
}

TEST(weak_safe_ptr_replacement) {
    i2c::functions::initialize();
    Strong first(i2c::functions::object_new(i2c::functions::defaults->object_class));
    Strong second(i2c::functions::object_new(i2c::functions::defaults->object_class));
    Weak observer = first;
    auto copy = observer;
    observer.emplace(second.ptr());
    if (!observer.matches(second.ptr()) || !copy.matches(first.ptr())) {
        LOG_FAIL("weak_safe_ptr: emplace changed the wrong observer");
        return;
    }
    observer.swap(copy);
    if (!observer.matches(first.ptr()) || !copy.matches(second.ptr())) {
        LOG_FAIL("weak_safe_ptr: swap did not exchange the two handles");
        return;
    }
    observer = second;
    copy = first.ptr();
    if (!observer.matches(second.ptr()) || !copy.matches(first.ptr())) {
        LOG_FAIL("weak_safe_ptr: strong or raw assignment lost the target");
        return;
    }
    observer.emplace(nullptr);
    copy = Strong{};
    if (!observer.expired() || !copy.expired() || !first || !second) {
        LOG_FAIL("weak_safe_ptr: empty replacement must clear only the observer");
        return;
    }
    LOG_OK("weak_safe_ptr: construction from safe_ptr, emplace, assignment and swap");
}

TEST(weak_safe_ptr_downgrade) {
    i2c::functions::initialize();
    Strong owner(i2c::functions::object_new(i2c::functions::defaults->object_class));
    auto observer = owner.downgrade();
    if (!owner || !observer.matches(owner.ptr())) {
        LOG_FAIL("weak_safe_ptr: lvalue downgrade consumed its owner");
        return;
    }
    auto other = owner;
    auto consumed = std::move(owner).downgrade();
    if (owner.convert() || !other || !consumed.matches(other.ptr()) || observer.lock().convert() != other.convert()) {
        LOG_FAIL("weak_safe_ptr: rvalue downgrade must consume just one owner");
        return;
    }
    LOG_OK("weak_safe_ptr: lvalue and consuming downgrade preserve other owners");
}

TEST(weak_safe_ptr_collection) {
    using namespace i2c::functions;
    initialize();
    Weak weak;
    Strong promoted;
    // A conservative GC can see stale pointers on the allocating thread. Let that thread exit
    // and keep raw references off the test runner's stack throughout the collection checks.
    il2cpp_thread([&] {
        Strong owner(object_new(defaults->object_class));
        weak = owner.downgrade();
        promoted = weak.lock();
    }).join();
    for (int i = 0; i < 3; ++i) {
        gc_collect(2);
    }
    bool retained = false;
    il2cpp_thread([&] {
        retained = promoted && !weak.expired() && weak.matches(promoted.ptr()) && promoted->klass == defaults->object_class;
        promoted.clear();
    }).join();
    if (!retained) {
        LOG_FAIL("weak_safe_ptr: lock failed to root the target after the original owner left scope");
        return;
    }
    bool collected = false;
    for (int i = 0; i < 5 && !collected; ++i) {
        gc_collect(2);
        il2cpp_thread([&] { collected = weak.expired() && !weak.lock().convert() && !weak.matches(object_new(defaults->object_class)); }).join();
    }
    if (!collected) {
        LOG_FAIL("weak_safe_ptr: target survived release of the final strong owner");
        return;
    }
    LOG_OK("weak_safe_ptr: promotion retained across three GCs and expired after final release");
}

TEST(weak_safe_ptr_unity_destruction) {
    i2c::functions::initialize();
    auto* object = i2c::new_ctor({"UnityEngine", "GameObject"}, StringW("WeakSafePtrTest"));
    safe_ptr<Il2CppObject*, true> owner(object);
    auto weak = owner.downgrade();
    bool live = weak.matches(object) && weak.lock().convert() == object;
    i2c::run_method({"UnityEngine", "Object"}, "DestroyImmediate", object);
    if (!live || owner || weak.expired() || !weak.matches(object) || weak.lock().convert()) {
        LOG_FAIL("weak_safe_ptr: destroyed GameObject must still match its rooted shell but fail promotion");
        return;
    }
    LOG_OK("weak_safe_ptr: live GameObject locks, destroyed rooted shell matches but cannot lock");
}

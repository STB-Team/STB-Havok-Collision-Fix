#include "NullCollidableFix.h"

namespace NullCollidableFix
{
	namespace
	{
		using Object = RE::hkpCollidable;
		using Filter = RE::hkpCollidableCollidableFilter;
		using Check = bool* (*)(const Filter*, bool*, const Object*, const Object*);
		constexpr std::size_t kSlot = 1;
		Check original = nullptr;
		std::atomic<std::uint64_t> rejected{ 0 };
		bool testResult;

		// SE 76676: RCX уже указывает на подобъект +0x10. RDX — буфер результата hkBool, также возвращаемый в RAX.
		bool* IsCollisionEnabled(const Filter* a_filter, bool* a_result, const Object* a_left, const Object* a_right)
		{
			if (a_left && a_right) {
				return original(a_filter, a_result, a_left, a_right);
			}
			*a_result = false;
			if (a_result != &testResult) {
				const auto count = rejected.fetch_add(1, std::memory_order_relaxed) + 1;
				if (ShouldLog(count)) {
					logger::warn("NullCollidable: pair rejected (missing {}, total {})",
						a_left ? "right" : a_right ? "left" : "both", count);
				}
			}
			return a_result;
		}
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> table{ REL::ID(289509) };
		const auto target = REL::ID(76676).address();
		if (reinterpret_cast<const std::uintptr_t*>(table.address())[kSlot] != target) {
			logger::warn("NullCollidable: pair filter already patched, skipped");
			return;
		}
		original = reinterpret_cast<Check>(target);
		table.write_vfunc(kSlot, IsCollisionEnabled);
		logger::info("NullCollidable: pair filter guarded");
	}

	void SelfTest()
	{
		const Filter* filter = RE::bhkCollisionFilter::GetSingleton();
		if (!filter || !original || (*reinterpret_cast<const Check* const*>(filter))[kSlot] != IsCollisionEnabled) {
			logger::error("NullCollidable self-test: hook not active");
			return;
		}
		const auto check = (*reinterpret_cast<const Check* const*>(filter))[kSlot];
		auto probe = [&](const Object* a_left, const Object* a_right, bool a_expected) {
			testResult = !a_expected;
			return check(filter, &testResult, a_left, a_right) == &testResult && testResult == a_expected;
		};
		Object left{}, right{};
		const bool missingLeft = probe(nullptr, &right, false);
		const bool missingRight = probe(&left, nullptr, false);
		const bool missingBoth = probe(nullptr, nullptr, false);
		// Нулевая группа разрешает пару; флаг запрета столкновений имеет приоритет над группой.
		const bool allowed = probe(&left, &right, true);
		right.broadPhaseHandle.collisionFilterInfo = 0x4000;
		const bool blocked = probe(&left, &right, false);
		logger::info("NullCollidable self-test: missingLeft={} missingRight={} missingBoth={} allowed={} blocked={}",
			missingLeft, missingRight, missingBoth, allowed, blocked);
	}
}

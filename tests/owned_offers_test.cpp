#include "owned_offers.h"
#include "owned_generation_mode.h"
#include "generator_code_patch.h"
#include <cstdlib>
#include <cstdio>

#define Check(value) do { if (!(value)) { std::fprintf(stderr, "Owned offers check failed: line %d\n", __LINE__); std::abort(); } } while (0)
extern "C" std::uint64_t ProbeBudgetStub(void* code, unsigned slot, unsigned carry);

struct alignas(8) Offer {
    std::array<unsigned char, 0x60> bytes{};
    Offer(const char* destination, std::uintptr_t cargo) {
        const auto text = reinterpret_cast<std::uintptr_t>(destination);
        const auto length = static_cast<std::uint32_t>(std::strlen(destination));
        std::memcpy(bytes.data()+0x18, &text, sizeof(text));
        std::memcpy(bytes.data()+0x20, &length, sizeof(length));
        std::memcpy(bytes.data()+0x58, &cargo, sizeof(cargo));
    }
    std::uintptr_t Address() { return reinterpret_cast<std::uintptr_t>(bytes.data()); }
    void Expires(std::uint32_t minute) { std::memcpy(bytes.data() + 0x48, &minute, sizeof(minute)); }
};

int main() {
    Check(ParseOwnedGenerationMode(L"")==OwnedGenerationMode::Optimized);
    Check(ParseOwnedGenerationMode(L"invalid")==OwnedGenerationMode::Optimized);
    for(auto mode:{OwnedGenerationMode::Optimized,OwnedGenerationMode::Disabled,OwnedGenerationMode::Stock})
        Check(ParseOwnedGenerationMode(OwnedGenerationModeValue(mode))==mode);
    unsigned native_calls=0,optimized_calls=0,patch_calls=0,expiry_calls=0;
    bool patched=true,can_patch=true;
    auto dispatch=[&](OwnedGenerationMode mode){return DispatchOwnedGeneration(mode,[&](bool enabled){
        ++patch_calls;if(!can_patch)return false;patched=enabled;return true;
    },[&]{Check(!patched);++native_calls;},[&]{Check(patched);++optimized_calls;},[&]{++expiry_calls;});};
    Check(dispatch(OwnedGenerationMode::Disabled));
    Check(native_calls==0&&optimized_calls==0&&patch_calls==0&&expiry_calls==1);
    Check(dispatch(OwnedGenerationMode::Stock));Check(native_calls==1&&!patched);
    Check(dispatch(OwnedGenerationMode::Optimized));Check(optimized_calls==1&&patched);
    can_patch=false;Check(!dispatch(OwnedGenerationMode::Stock));Check(native_calls==1&&optimized_calls==1);

    // Both native code sites must switch together and return to their exact
    // original bytes, including rollback when either write fails.
    std::array<unsigned char,5> clear_bytes{1,2,3,4,5};
    std::array<unsigned char,11> budget_bytes{6,7,8,9,10,11,12,13,14,15,16};
    GeneratorCodePatch policy;
    policy.clear=clear_bytes.data();policy.budget=budget_bytes.data();
    policy.original_clear=clear_bytes;policy.original_budget=budget_bytes;
    policy.modified_clear.fill(0xe8);policy.modified_budget.fill(0x90);
    unsigned writes=0,fail_write=0;
    auto write=[&](void* target,const void* bytes,std::size_t count){
        if(++writes==fail_write)return false;std::memcpy(target,bytes,count);return true;
    };
    Check(policy.Apply(true,write));Check(policy.active&&clear_bytes==policy.modified_clear&&budget_bytes==policy.modified_budget);
    Check(policy.Apply(true,write)&&writes==2); // No per-company code writes.
    Check(policy.Apply(false,write));Check(!policy.active&&clear_bytes==policy.original_clear&&budget_bytes==policy.original_budget);
    for(unsigned failure:{1u,2u}){
        writes=0;fail_write=failure;Check(!policy.Apply(true,write));
        Check(policy.healthy&&!policy.active&&clear_bytes==policy.original_clear&&budget_bytes==policy.original_budget);
    }
    fail_write=0;Check(policy.Apply(true,write));
    for(unsigned failure:{1u,2u}){
        writes=0;fail_write=failure;Check(!policy.Apply(false,write));
        Check(policy.healthy&&policy.active&&clear_bytes==policy.modified_clear&&budget_bytes==policy.modified_budget);
    }
    fail_write=0;Check(policy.Apply(false,write));
    unsigned failures=0;
    Check(!policy.Apply(true,[&](void*,const void*,std::size_t){++failures;return false;}));
    Check(!policy.healthy&&!policy.Apply(false,write)); // Failed rollback disables further dispatch.
    Check(ManualAttemptBudget(0,10)==5 && ManualAttemptBudget(1,10)==4 && ManualAttemptBudget(4,10)==1);
    Check(ManualAttemptBudget(5,10)==0 && ManualAttemptBudget(0,2)==2 && ManualAttemptBudget(0,0)==0);
    Check(ManualAttemptBudget(0,10,true)==6 && ManualAttemptBudget(4,10,true)==2);
    bool manual = false; std::uint32_t active_budget = 1;
    { ManualGenerationScope scope(manual,active_budget,5); Check(manual && active_budget==5); }
    Check(!manual && active_budget==1);
    for (unsigned slot : {0x70u,0x78u}) {
        std::uint32_t budget = 1;
        const auto code = MakeAttemptBudgetStub(reinterpret_cast<std::uintptr_t>(&budget), slot);
        auto* executable = VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE); Check(executable);
        std::memcpy(executable,code.data(),code.size()); DWORD previous = 0;
        std::memcpy(static_cast<unsigned char*>(executable)+64,AttemptBudgetUnwindInfo.data(),AttemptBudgetUnwindInfo.size());
        Check(VirtualProtect(executable,4096,PAGE_EXECUTE_READ,&previous));
        FlushInstructionCache(GetCurrentProcess(),executable,code.size());
        RUNTIME_FUNCTION function{0,static_cast<DWORD>(code.size()),64};
        Check(RtlAddFunctionTable(&function,1,reinterpret_cast<DWORD64>(executable)));
        DWORD64 lookup_base = 0;
        Check(RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(executable)+13,&lookup_base,nullptr)==&function);
        for (unsigned offset : {0u,1u,13u,22u}) {
            std::array<DWORD64,3> stack{0x1122334455667788,0x123456789abcdef0,0};
            CONTEXT context{};
            context.Rip = reinterpret_cast<DWORD64>(executable)+offset;
            context.Rsp = reinterpret_cast<DWORD64>(stack.data()+(offset==0 || offset==22 ? 1 : 0));
            PVOID handler = nullptr; DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER,reinterpret_cast<DWORD64>(executable),context.Rip,&function,&context,&handler,&frame,nullptr);
            Check(context.Rip==stack[1] && context.Rsp==reinterpret_cast<DWORD64>(stack.data()+2));
        }
        for (unsigned value : {1u,2u,5u,10u,0xfedcba98u}) {
            budget = value;
            Check(ProbeBudgetStub(executable,slot,0)==value);
            Check(ProbeBudgetStub(executable,slot,1)==value);
        }
        Check(RtlDeleteFunctionTable(&function));
        VirtualFree(executable,0,MEM_RELEASE);
    }

    constexpr std::uint32_t deadline = 10000;
    for (unsigned i = 0; i < 10; ++i) {
        const auto seed = ManualTimerSeed(deadline,12345,i);
        Check(seed>deadline && seed<=deadline+1000000);
        for (unsigned j = 0; j < i; ++j) Check(seed!=ManualTimerSeed(deadline,12345,j));
    }

    Offer old("destination.a",1), duplicate_old("destination.a",1),
          different_cargo("destination.a",2), different_destination("destination.b",1),
          duplicate_new("destination.b",1);
    std::array<std::uintptr_t,8> pointers{old.Address(),duplicate_old.Address(),different_cargo.Address(),
        different_destination.Address(),duplicate_new.Address()};
    GameOfferVector offers{123,pointers.data(),5,pointers.size()};
    std::vector<std::uintptr_t> released;
    auto release = [&](GameOfferVector& removed) { Check(removed.vtable==123); released.insert(released.end(),removed.data,removed.data+removed.count); };
    Check(PruneNewOffers(offers,1,release).duplicates==2);
    Check(offers.count==3 && pointers[0]==old.Address() && pointers[1]==different_cargo.Address() && pointers[2]==different_destination.Address());
    Check(pointers[3]==0 && pointers[4]==0 && released.size()==2);
    Check(released[0]==duplicate_old.Address() && released[1]==duplicate_new.Address());
    Check(PruneNewOffers(offers,3,release).duplicates==0 && released.size()==2);

    // Reproduce the first-slot trap: the special path yields the same logical offer;
    // the ordinary paths in slots 1..4 yield distinct destinations. Count unique additions only.
    Offer special("special",1), repeated_special("special",1),
          a("a",1), b("b",1), c("c",1), d("d",1), e("e",1);
    pointers = {}; offers = {123,pointers.data(),0,pointers.size()};
    auto invoke = [&](unsigned budget) {
        std::array<std::uintptr_t,6> candidates{offers.count ? repeated_special.Address() : special.Address(),a.Address(),b.Address(),c.Address(),d.Address(),e.Address()};
        for (unsigned slot = 0; slot < budget; ++slot) offers.data[offers.count++]=candidates[slot];
    };
    invoke(1); invoke(1);
    Check(PruneNewOffers(offers,0,release).duplicates==1 && offers.count==1);
    pointers = {}; offers.count=0;
    invoke(ManualAttemptBudget(0,10,true));
    const auto capped = PruneNewOffers(offers,0,release);
    Check(capped.duplicates==0 && capped.excess==1 && offers.count==5);
    // An existing special offer must not consume any of the five NEW offers.
    pointers = {}; pointers[0]=special.Address(); offers.count=1;
    invoke(ManualAttemptBudget(0,10,true));
    Check(PruneNewOffers(offers,1,release).duplicates==1 && offers.count==6);
    // With four new offers already retained, the retry must reach regular slot one.
    pointers = {special.Address(),a.Address(),b.Address(),c.Address(),d.Address()}; offers.count=5;
    const auto last_budget = ManualAttemptBudget(4,10,true);
    std::array<std::uintptr_t,2> last{repeated_special.Address(),e.Address()};
    for (unsigned slot=0;slot<last_budget;++slot) offers.data[offers.count++]=last[slot];
    Check(PruneNewOffers(offers,1,release).duplicates==1 && offers.count==6);
    // If there is only one valid combination, repeats cannot manufacture five unique offers.
    pointers = {}; offers.count=0;
    for (unsigned attempt=0;attempt<20 && offers.count<5;++attempt) {
        const auto budget=ManualAttemptBudget(offers.count,10,true);
        for (unsigned slot=0;slot<budget;++slot) offers.data[offers.count++]=special.Address();
        PruneNewOffers(offers,0,release);
    }
    Check(offers.count==1);
    GameOfferVector empty{}; Check(PruneNewOffers(empty,0,release).duplicates==0);

    // Automatic stock, two manual replacements, then automatic stock at the latest deadline.
    auto release_batch = [&](GameOfferVector& batch) {
        release(batch);
        std::fill_n(batch.data, batch.count, 0);
        batch.count = 0;
    };
    pointers = {};
    offers.count = 0;
    unsigned automatic_calls = 0;
    auto automatic = [&] {
        ++automatic_calls;
        offers.data[offers.count++] = special.Address();
    };
    special.Expires(100);
    RefillEmptyOwnedOffers(offers, 1, automatic, release_batch);
    Check(offers.count == 1 && automatic_calls == 1);

    std::array<Offer*, 6> first{&a, &b, &c, &d, &e, &repeated_special};
    std::array<Offer, 5> second{{{"f",1}, {"g",1}, {"h",1}, {"i",1}, {"j",1}}};
    constexpr std::uint32_t first_deadline = 100 + 48 * 60;
    constexpr std::uint32_t second_deadline = 110 + 48 * 60;
    const auto first_refresh = ReplaceOwnedOffers(offers, 10, true, [&](std::uint32_t budget, unsigned attempt) {
        Check(attempt == 0 && budget == 6 && offers.count == 0);
        for (unsigned i = 0; i < budget; ++i) {
            first[i]->Expires(first_deadline);
            offers.data[offers.count++] = first[i]->Address();
        }
    }, release_batch);
    Check(offers.count == 5 && first_refresh.excess == 1);
    RefillEmptyOwnedOffers(offers, 105, automatic, release_batch);
    Check(offers.count == 5 && automatic_calls == 1);

    const auto released_before = released.size();
    ReplaceOwnedOffers(offers, 10, false, [&](std::uint32_t budget, unsigned attempt) {
        Check(attempt == 0 && budget == 5 && offers.count == 0);
        for (unsigned i = 0; i < budget; ++i) {
            second[i].Expires(second_deadline);
            offers.data[offers.count++] = second[i].Address();
        }
    }, release_batch);
    Check(offers.count == 5 && released.size() == released_before + 5);
    Check(offers.data[0] == second[0].Address());
    RefillEmptyOwnedOffers(offers, first_deadline, automatic, release_batch);
    Check(offers.count == 5 && automatic_calls == 1);
    special.Expires(second_deadline + 48 * 60);
    RefillEmptyOwnedOffers(offers, second_deadline, automatic, release_batch);
    RefillEmptyOwnedOffers(offers, second_deadline + 1, automatic, release_batch);
    Check(offers.count == 1 && automatic_calls == 2 && offers.data[0] == special.Address());

    // Empty or ineligible companies get a single attempt on each native refresh.
    unsigned failed_attempts = 0;
    RefillEmptyOwnedOffers(empty, second_deadline, [&] { ++failed_attempts; }, release_batch);
    Check(failed_attempts == 1 && empty.count == 0);
    // Failed refreshes keep old offers, including allocation failures after generation.
    pointers={a.Address(),b.Address()};offers={123,pointers.data(),2,pointers.size()};
    auto before_safe=released.size();
    auto unchanged=ReplaceOwnedOffersSafely(offers,10,false,[&](auto,auto){},release_batch,[](auto&,auto){return true;});
    Check(!unchanged.committed && offers.count==2 && offers.data==pointers.data() && released.size()==before_safe);
    auto allocation_failure=ReplaceOwnedOffersSafely(offers,10,false,[&](auto,auto){
        for(auto& job:second)offers.data[offers.count++]=job.Address();
    },release_batch,[](auto&,auto){return false;});
    Check(!allocation_failure.committed && offers.count==2 && offers.data[0]==a.Address());
    Check(released.size()==before_safe+5);
    before_safe=released.size();
    auto changed=ReplaceOwnedOffersSafely(offers,10,false,[&](auto,auto){
        for(auto& job:second)offers.data[offers.count++]=job.Address();
    },release_batch,[](auto&,auto){return true;});
    Check(changed.committed && offers.count==5 && offers.data==pointers.data() && offers.data[0]==second[0].Address());
    Check(released.size()==before_safe+2);
    std::puts("Budget stub execution/unwinding, manual scope, slot variety and native-key duplicate filtering passed.");
    std::puts("Owned cargo follows 1 -> 5 -> 5 -> 1, with one automatic attempt after expiry.");
}

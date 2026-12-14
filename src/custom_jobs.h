#pragma once
#include "custom_job_catalog.h"
#include "game_profile.h"
#include "custom_job_creation.h"
#include <filesystem>
#include <memory>
#include <string_view>

namespace custom_jobs {
enum class Availability { UnsupportedCode, Ready };
struct View {
    CargoSkills driver_skills{};
    DistanceSkill distance_skill{};
    std::uint64_t session = 0;
    bool supported = false;
    bool american = false;
    bool owned_trailer_attached = false;
    bool scanned = false;
    bool names_supported = false;
    bool creation_supported = false;
    bool delivery_time_supported = false;
    bool has_creation_result = false;
    CreateResult creation_result;
    std::uint64_t creation_receipt = 0;
    Availability availability = Availability::UnsupportedCode;
    Catalog catalog;
    TrailerCargos trailer_cargos;
    std::string error;
};
using Logger = void(*)(const char*);
void Initialize(std::uintptr_t module, std::size_t image_size, Logger logger);
void Reset();
void Observe(std::uintptr_t economy, bool ready);
void Scan(std::uintptr_t economy);
bool ScanBusy();
std::uint64_t ScanDone();
std::uint64_t ScanTotal();
void TickScan(std::uintptr_t economy);
void RefreshTrailerCargos();
bool SetTrailerConnected(bool connected);
bool OwnedTrailerAttached(std::uintptr_t economy);
bool RoadTripOnly(std::uintptr_t company);
void EnableCreation(const GameProfile& core,const CreationCode& code,creation::Backend backend);
std::shared_ptr<const DepotDistances> DistancesFrom(std::uint64_t session,const Company& origin);
bool QueueCreation(const JobRequest& request);
std::optional<creation::RouteDistance> PreviewDistance(std::uint64_t session,const std::string& origin,const std::string& destination);
void CancelCreation();
CreateResult ExecuteCreation(std::uintptr_t economy,std::uint64_t* receipt=nullptr);
std::string CreationMessage(CreateResult result,bool russian);
std::shared_ptr<const View> Snapshot();
void Shutdown();
bool ContainsName(std::string_view text, std::string_view query);
#ifdef CARGO_CONTROL_CATALOG_PREVIEW
// Offline renderer fixture only; this entry point is absent from the DLL.
void PreviewCatalog(Catalog catalog,std::string error={});
#endif
}

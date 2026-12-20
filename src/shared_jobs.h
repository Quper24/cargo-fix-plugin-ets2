#pragma once
#include "custom_job_request.h"
#include "convoy_point.h"
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

namespace shared_jobs {
struct Job {
    bool american = false;
    std::string origin, destination, cargo;
    bool all_cargos = false, delivery_time_x4 = false;
    convoy_point::Point pickup;
    double pickup_expires_unix=0;
};
enum class CurrentStatus { None, Shareable, Unsupported, Incomplete };
struct CurrentJob {
    CurrentStatus status = CurrentStatus::None;
    Job job;
};
void SetCurrentJob(CurrentJob current);
std::shared_ptr<const CurrentJob> CurrentJobSnapshot();

struct Company { std::string id, name, website; int number=0,logo_version=0; };
int LastCompany();
void SelectCompany(int number);
bool LoadBadge(const Company& company);
void OpenWebsite(const std::string& url);
struct HistoryOrder {
    std::string date, game, route, cargo;
    int km=0;
    std::optional<custom_jobs::JobRequest> request;
};
void RecordOrder(const custom_jobs::JobRequest& request,const std::string& route,const std::string& cargo,bool american,int km);
std::vector<HistoryOrder> OrderHistory();
struct ConvoyJob {
    std::string id;
    Job job;
    std::string start, end, note, alternate;
    int number=0, distance=0, received=-1;
    double starts_unix=0, ends_unix=0;
    bool favorite=false;
    std::string origin_label, destination_label, cargo_label;
    convoy_point::Point pickup;
};
struct ConvoyDetails {
    std::string title, description, starts_msk, ends_msk;
    double starts_unix = 0, ends_unix = 0;
};
struct Convoy {
    std::string id;
    ConvoyDetails details;
    std::vector<ConvoyJob> jobs;
    int revision=0;
    std::string company, date;
    bool archived=false;
    std::string source_id;
};

// Exchange files never carry the company binding or server revision.
struct LibraryPreview {
    std::vector<Convoy> additions, conflicts;
    size_t duplicates=0, duplicate_legs=0, invalid=0;
};
std::string LibraryFileName(const std::filesystem::path&);
bool ExportLibrary(const std::filesystem::path&,const std::vector<Convoy>&,bool drafts=false,bool coordinates=true);
bool PreviewLibrary(const std::filesystem::path&,const std::vector<Convoy>&,LibraryPreview&);
bool MergeLibrary(std::vector<Convoy>&,const LibraryPreview&,bool copies);
std::vector<std::filesystem::path> LibraryBackups();
bool RestoreLibrary(std::vector<Convoy>&,const std::filesystem::path&);
std::string ConvoyUuid();
bool LoadConvoyLibrary(std::vector<Convoy>& plans);
bool SaveConvoyLibrary(const std::vector<Convoy>& plans);
bool PublishSchedule(const Convoy& plan);


enum class Status { Ok, Offline, InvalidCode, CodeUnavailable, Cooldown, RateLimited, InvalidResponse, StorageError,
                    ConvoysUnavailable, ConvoyJobUnavailable, ConvoyNotStarted, LogisticLoginRequired,
                    LogisticPermissionRequired, InvalidPairing, InvalidConvoyWindow, ActiveJobLimit,
                    InvalidConvoyDetails, BrowserUnavailable, ConvoyUnavailable, ConvoyLimit, ScheduleChanged };
struct Result {
    Status status = Status::Offline;
    std::string code;
    std::optional<Job> job;
    std::string pairing;
    std::vector<Company> companies;
    std::vector<Convoy> convoys;
    bool installation_reset = false;
    Result() = default;
    explicit Result(Status value) : status(value) {}
};

void Initialize(const std::filesystem::path& directory);
struct UpdateNotice { std::string version,url,notes; };
void SetMenuVisible(bool visible);
void CheckUpdate();
void StopUpdate();
const UpdateNotice& UpdateInfo(std::string_view current);
bool NewerVersion(std::string_view latest,std::string_view current);
void Shutdown();
bool Enabled();
bool EnabledInSettings();
bool SetEnabled(bool enabled);
bool Busy();
bool Publish(const Job& job);
bool Lookup(std::string_view code);
bool ListCompanies();
bool ListConvoys(std::string_view company_id,bool managed=false);
bool ReportReceived(std::string_view job_id);
bool LookupConvoyJob(std::string_view job_id,bool alternate=false);
bool BeginLogisticLogin();
bool CompleteLogisticLogin(std::string_view pairing,std::string_view code);
bool ListManagedCompanies();
bool LogoutLogistic();
bool CreateConvoy(std::string_view company,const Job& job,const std::string& title,const std::string& description,
                  const std::string& starts,const std::string& ends);
bool EditConvoy(std::string_view company,std::string_view convoy,const std::string& title,const std::string& description,
                const std::optional<std::pair<std::string,std::string>>& schedule);
bool CloseConvoy(std::string_view company,std::string_view convoy);
bool ResetInstallation();
std::optional<Result> Poll();
}

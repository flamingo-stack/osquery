/**
 * Copyright (c) 2014-present, The osquery authors
 *
 * This source code is licensed as defined by the LICENSE file found in the
 * root directory of this source tree.
 *
 * SPDX-License-Identifier: (Apache-2.0 OR GPL-2.0-only)
 */

#include <osquery/tables/system/windows/startup_items.h>

#include <map>
#include <string_view>

#include <osquery/utils/system/system.h>

#include <boost/algorithm/string.hpp>
#include <boost/tokenizer.hpp>

#include <osquery/core/core.h>
#include <osquery/core/tables.h>
#include <osquery/filesystem/filesystem.h>
#include <osquery/logger/logger.h>
#include <osquery/sql/sql.h>

#include <osquery/core/windows/wmi.h>
#include <osquery/tables/system/windows/registry.h>

#include <osquery/process/process.h>
#include <osquery/utils/conversions/split.h>
#include <osquery/utils/conversions/tryto.h>
#include <osquery/utils/conversions/windows/strings.h>
#include <osquery/utils/system/env.h>

namespace fs = boost::filesystem;

namespace osquery {
namespace tables {

const std::set<std::string> kStartupRegKeys = {
    "HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run%",
    "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows"
    "\\CurrentVersion\\Run%",
    "HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
    "\\Policies\\Explorer\\Run%",
    "HKEY_USERS\\%\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run%",
    "HKEY_USERS\\%\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows"
    "\\CurrentVersion\\Run%",
    "HKEY_USERS\\%\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
    "\\Policies\\Explorer\\Run%",
};
const std::set<std::string> kStartupFolderDirectories = {
    "C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\Startup\\%%",
    "C:\\Users\\%\\AppData\\Roaming\\Microsoft\\Windows\\Start "
    "Menu\\Programs\\Startup\\%%"};
const std::set<std::string> kStartupStatusRegKeys = {
    "HKEY_LOCAL_"
    "MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupAp"
    "proved\\%%",
    "HKEY_USERS\\%"
    "\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved"
    "\\%%",
};

bool isStartupItemDisabled(const std::string& approved) {
  return (tryTo<int>(approved.substr(0, 2), 16).takeOr(0) & 1) != 0;
}

namespace {

const std::wstring kMachineHive = L"HKEY_LOCAL_MACHINE";
const std::wstring kUsersHive = L"HKEY_USERS";
const std::wstring kApprovedKey =
    L"\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved"
    L"\\";
const std::wstring kUserStartupDirectory =
    L"\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs\\Startup";
const std::wstring kMachineStartupDirectory =
    L"C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\Startup";

int compareWindowsNames(std::wstring_view lhs, std::wstring_view rhs) {
  const auto order = CompareStringOrdinal(lhs.data(),
                                          static_cast<int>(lhs.size()),
                                          rhs.data(),
                                          static_cast<int>(rhs.size()),
                                          TRUE);
  return order == 0 ? lhs.compare(rhs) : order - CSTR_EQUAL;
}

struct WindowsNameLess {
  bool operator()(const std::wstring& lhs, const std::wstring& rhs) const {
    return compareWindowsNames(lhs, rhs) < 0;
  }
};

using StartupFolderOwners =
    std::map<std::wstring, std::wstring, WindowsNameLess>;
using ApprovalStatuses = std::map<std::wstring,
                                  std::map<std::wstring, bool, WindowsNameLess>,
                                  WindowsNameLess>;

std::wstring normalizeDirectory(const std::string& path) {
  auto wide_path = stringToWstring(path);
  const auto end = wide_path.find_last_not_of(L"\\");
  return end == std::wstring::npos ? L"" : wide_path.substr(0, end + 1);
}

StartupFolderOwners startupFolderOwners(const QueryData& profiles) {
  StartupFolderOwners owners;
  for (const auto& profile : profiles) {
    const auto directory = normalizeDirectory(profile.at("directory"));
    const auto sid = stringToWstring(profile.at("uuid"));
    const auto sid_prefix = std::wstring_view(sid).substr(0, 4);
    if (directory.empty() || compareWindowsNames(sid_prefix, L"S-1-") != 0) {
      continue;
    }

    auto [owner, inserted] =
        owners.emplace(directory + kUserStartupDirectory, sid);
    if (!inserted && compareWindowsNames(owner->second, sid) != 0) {
      owner->second.clear();
    }
  }
  return owners;
}

std::wstring registryApprovalPath(const std::wstring& source) {
  const auto hive_end = source.find(L'\\');
  if (hive_end == std::wstring::npos) {
    return {};
  }

  const std::wstring_view hive(source.data(), hive_end);
  auto scope_end = hive_end;
  if (compareWindowsNames(hive, kUsersHive) == 0) {
    scope_end = source.find(L'\\', hive_end + 1);
    if (scope_end == std::wstring::npos) {
      return {};
    }
  } else if (compareWindowsNames(hive, kMachineHive) != 0) {
    return {};
  }

  const auto key = std::wstring_view(source).substr(scope_end);
  const auto scope = source.substr(0, scope_end);
  if (compareWindowsNames(
          key, L"\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run") == 0) {
    return scope + kApprovedKey + L"Run";
  }
  if (compareWindowsNames(key,
                          L"\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\Curren"
                          L"tVersion\\Run") == 0) {
    return scope + kApprovedKey + L"Run32";
  }

  return {};
}

std::wstring approvalPath(const Row& row, const StartupFolderOwners& owners) {
  const auto source = stringToWstring(row.at("key"));
  const auto prefix = std::wstring_view(source).substr(0, 5);
  if (compareWindowsNames(prefix, L"HKEY_") == 0) {
    return registryApprovalPath(source);
  }

  const auto directory = normalizeDirectory(row.at("key"));
  if (compareWindowsNames(directory, kMachineStartupDirectory) == 0) {
    return kMachineHive + kApprovedKey + L"StartupFolder";
  }
  const auto owner = owners.find(directory);
  if (owner == owners.end() || owner->second.empty()) {
    return {};
  }
  return kUsersHive + L"\\" + owner->second + kApprovedKey + L"StartupFolder";
}

bool isDisabledApproval(const Row& approval) {
  const auto& data = approval.at("data");
  return approval.at("type") == "REG_BINARY" && data.size() == 24 &&
         data.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos &&
         isStartupItemDisabled(data);
}

ApprovalStatuses indexApprovalStatuses(const QueryData& approvals) {
  ApprovalStatuses statuses;
  for (const auto& row : approvals) {
    if (row.at("type") == "subkey") {
      continue;
    }

    const auto disabled = isDisabledApproval(row);
    auto& names = statuses[stringToWstring(row.at("key"))];
    auto [state, inserted] =
        names.emplace(stringToWstring(row.at("name")), disabled);
    if (!inserted && !disabled) {
      state->second = false;
    }
  }
  return statuses;
}

} // namespace

void assignStartupApprovalStatuses(QueryData& entries,
                                   const QueryData& approvals,
                                   const QueryData& profiles) {
  const auto owners = startupFolderOwners(profiles);
  const auto approval_statuses = indexApprovalStatuses(approvals);
  for (auto& entry : entries) {
    entry["status"] = "enabled";
    const auto key = approvalPath(entry, owners);
    if (key.empty()) {
      continue;
    }

    const auto states = approval_statuses.find(key);
    if (states == approval_statuses.end()) {
      continue;
    }
    const auto status = states->second.find(stringToWstring(entry.at("name")));
    if (status != states->second.end() && status->second) {
      entry["status"] = "disabled";
    }
  }
}

bool parseStartupPath(const std::string& entry, Row& r) {
  // In case the path is already quoted, splitArgs(...) extract correctly the
  // path with/without spaces
  const auto argsp = splitArgs(entry);

  if (!argsp.has_value()) {
    return false;
  }

  if (pathExists(entry)) {
    r["path"] = entry;
    return true;
  }

  auto args = argsp.value();

  // We already tested for emptyness
  auto path = args[0];

  if (args.size() == 1) {
    r["path"] = path;
    return true;
  }

  if (pathExists(path)) {
    r["path"] = path;
    r["args"] = boost::join(
        std::vector<std::string>{std::begin(args) + 1, std::end(args)}, " ");
    return true;
  }

  auto end = std::end(args);

  std::vector<std::string> tmp_path(std::begin(args), end);

  while (!pathExists(path)) {
    path = boost::join(tmp_path, " ");
    tmp_path = std::vector<std::string>{std::begin(args), --end};

    if (std::begin(args) == end) {
      return false;
    }
  }

  // We have a path and arguments
  r["path"] = path;
  r["args"] =
      boost::join(std::vector<std::string>{end + 1, std::end(args)}, " ");
  return true;
}

QueryData genStartupItems(QueryContext& context) {
  QueryData results;

  // These are UNION instead of OR to workaround #3145
  std::string startupSubQuery =
      "SELECT name,data,key FROM (select name,data,key,type from registry "
      "WHERE key LIKE \"" +
      boost::join(kStartupRegKeys,
                  "\" UNION SELECT name,data,key,type FROM registry WHERE key "
                  "LIKE \"") +
      "\") WHERE NOT (type = \"subkey\" OR name = \"" + kDefaultRegName + "\")";
  std::string startupFolderSubQuery =
      "SELECT filename,path,directory FROM file WHERE path LIKE \"" +
      boost::join(kStartupFolderDirectories, "\" OR path LIKE \"") + "\"";
  std::string statusQuery =
      "SELECT key,name,data,type FROM registry WHERE key LIKE \"" +
      boost::join(kStartupStatusRegKeys,
                  "\" UNION SELECT key,name,data,type FROM registry WHERE key "
                  "LIKE \"") +
      "\"";
  SQL startup_results(startupSubQuery + " UNION " + startupFolderSubQuery);
  auto& startup_rows = startup_results.rows();
  const SQL approval_rows(statusQuery);
  const SQL profiles("SELECT directory,uuid FROM users");
  assignStartupApprovalStatuses(
      startup_rows, approval_rows.rows(), profiles.rows());

  for (const auto& startup : startup_rows) {
    Row r;

    if (boost::starts_with(startup.at("key"), "HKEY_LOCAL_MACHINE") ||
        boost::starts_with(startup.at("key"), "C:\\ProgramData")) {
      r["username"] = "SYSTEM";
    } else if (boost::starts_with(startup.at("key"), "C:\\Users")) {
      auto dirs = osquery::split(startup.at("key"), "\\");
      if (dirs.size() > 2) {
        r["username"] = dirs[2];
      }
    } else {
      std::string username;
      if (getUsernameFromKey(startup.at("key"), username).ok()) {
        r["username"] = std::move(username);
      } else {
        LOG(INFO) << "Failed to get username from sid";
      }
    }

    const auto data = startup.at("data");
    if (!parseStartupPath(data, r)) {
      continue;
    }

    r["status"] = startup.at("status");
    r["name"] = startup.at("name");
    r["source"] = startup.at("key");
    r["type"] = "Startup Item";
    results.push_back(r);
  }
  return results;
}
} // namespace tables
} // namespace osquery

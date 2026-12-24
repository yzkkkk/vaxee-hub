#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <array>
#include <algorithm>
#include <cstdio>

namespace vaxee {

constexpr uint16_t VID = 0x3057;
constexpr uint16_t USAGE_PAGE = 0xFF05;
constexpr uint16_t USAGE = 0x0001;
constexpr uint8_t REPORT_ID = 0x0E;
constexpr uint8_t HEADER = 0xA5;

constexpr uint8_t RW_READ = 0x01;
constexpr uint8_t RW_WRITE = 0x02;
constexpr uint8_t RW_ACK = 0x03;

constexpr uint8_t CMD_FIRMWARE = 0x01;
constexpr uint8_t CMD_ACTIVE_DPI_STAGE = 0x02;
constexpr uint8_t CMD_DPI_STAGE_FLAGS = 0x03;
constexpr uint8_t CMD_DPI_STAGE = 0x04;
constexpr uint8_t CMD_POLLING_RATE = 0x07;
constexpr uint8_t CMD_TRACKING_MODE = 0x08;
constexpr uint8_t CMD_MOUSE_PID = 0x0A;
constexpr uint8_t CMD_BATTERY = 0x0B;
constexpr uint8_t CMD_CHARGING = 0x10;

constexpr std::array<int, 5> POLLING_RATES = {500, 1000, 2000, 4000, 8000};

// Dynamically loaded Win32 HID / CfgMgr32 APIs (zero import-lib issues)
struct HidApi {
    struct HIDD_ATTRIBUTES {
        ULONG Size;
        USHORT VendorID;
        USHORT ProductID;
        USHORT VersionNumber;
    };
    struct HIDP_CAPS {
        USHORT Usage;
        USHORT UsagePage;
        USHORT InputReportByteLength;
        USHORT OutputReportByteLength;
        USHORT FeatureReportByteLength;
        USHORT Reserved[17];
        USHORT NumberLinkCollectionNodes;
        USHORT NumberInputButtonCaps;
        USHORT NumberInputValueCaps;
        USHORT NumberInputDataIndices;
        USHORT NumberOutputButtonCaps;
        USHORT NumberOutputValueCaps;
        USHORT NumberOutputDataIndices;
        USHORT NumberFeatureButtonCaps;
        USHORT NumberFeatureValueCaps;
        USHORT NumberFeatureDataIndices;
    };

    using FnCmSize = DWORD(WINAPI*)(PULONG, LPGUID, LPCWSTR, ULONG);
    using FnCmList = DWORD(WINAPI*)(LPGUID, LPCWSTR, LPWSTR, ULONG, ULONG);
    using FnGetAttr = BOOLEAN(WINAPI*)(HANDLE, HIDD_ATTRIBUTES*);
    using FnGetProd = BOOLEAN(WINAPI*)(HANDLE, PVOID, ULONG);
    using FnGetPP = BOOLEAN(WINAPI*)(HANDLE, void**);
    using FnFreePP = BOOLEAN(WINAPI*)(void*);
    using FnGetCaps = LONG(WINAPI*)(void*, HIDP_CAPS*);
    using FnSetFeat = BOOLEAN(WINAPI*)(HANDLE, PVOID, ULONG);
    using FnGetFeat = BOOLEAN(WINAPI*)(HANDLE, PVOID, ULONG);

    FnCmSize CM_Get_Device_Interface_List_SizeW = nullptr;
    FnCmList CM_Get_Device_Interface_ListW = nullptr;
    FnGetAttr HidD_GetAttributes = nullptr;
    FnGetProd HidD_GetProductString = nullptr;
    FnGetPP HidD_GetPreparsedData = nullptr;
    FnFreePP HidD_FreePreparsedData = nullptr;
    FnGetCaps HidP_GetCaps = nullptr;
    FnSetFeat HidD_SetFeature = nullptr;
    FnGetFeat HidD_GetFeature = nullptr;
    bool loaded = false;

    static HidApi& get() {
        static HidApi api;
        if (!api.loaded) {
            HMODULE cm = LoadLibraryW(L"cfgmgr32.dll");
            HMODULE hid = LoadLibraryW(L"hid.dll");
            if (cm && hid) {
                api.CM_Get_Device_Interface_List_SizeW = (FnCmSize)GetProcAddress(cm, "CM_Get_Device_Interface_List_SizeW");
                api.CM_Get_Device_Interface_ListW = (FnCmList)GetProcAddress(cm, "CM_Get_Device_Interface_ListW");
                api.HidD_GetAttributes = (FnGetAttr)GetProcAddress(hid, "HidD_GetAttributes");
                api.HidD_GetProductString = (FnGetProd)GetProcAddress(hid, "HidD_GetProductString");
                api.HidD_GetPreparsedData = (FnGetPP)GetProcAddress(hid, "HidD_GetPreparsedData");
                api.HidD_FreePreparsedData = (FnFreePP)GetProcAddress(hid, "HidD_FreePreparsedData");
                api.HidP_GetCaps = (FnGetCaps)GetProcAddress(hid, "HidP_GetCaps");
                api.HidD_SetFeature = (FnSetFeat)GetProcAddress(hid, "HidD_SetFeature");
                api.HidD_GetFeature = (FnGetFeat)GetProcAddress(hid, "HidD_GetFeature");
                api.loaded = api.CM_Get_Device_Interface_List_SizeW && api.CM_Get_Device_Interface_ListW &&
                             api.HidD_GetAttributes && api.HidD_GetPreparsedData && api.HidD_FreePreparsedData &&
                             api.HidP_GetCaps && api.HidD_SetFeature && api.HidD_GetFeature;
            }
        }
        return api;
    }
};

inline bool is_dongle_pid(uint16_t pid) {
    return pid == 0x0005 || pid == 0x1001 || pid == 0x1002 || pid == 0x2001 || pid == 0x2002;
}

inline int dongle_max_hz(uint16_t pid) {
    if (pid == 0x2002) return 8000;
    if (pid == 0x1002 || pid == 0x2001) return 4000;
    return 1000;
}

inline std::wstring dongle_label(uint16_t pid) {
    switch (pid) {
        case 0x0005:
        case 0x1001: return L"VAXEE 1K 接收器";
        case 0x1002: return L"VAXEE 4K 接收器";
        case 0x2001: return L"VAXEE 4K 接收器 (VXD02)";
        case 0x2002: return L"VAXEE 8K 接收器";
        default: return L"USB 有线直连";
    }
}

inline std::wstring mouse_name_from_pid(uint16_t pid) {
    switch (pid) {
        case 0x1003: return L"VAXEE XE Wireless";
        case 0x1004: return L"ZYGEN NP-01S Wireless";
        case 0x1005: return L"VAXEE OUTSET AX Wireless";
        case 0x1006: return L"ZYGEN NP-01 Wireless";
        case 0x1007: return L"VAXEE XE-S Wireless";
        case 0x1008: return L"VAXEE XE-S-L Wireless";
        case 0x1009: return L"VAXEE x NINJUTSO Sora Wireless";
        case 0x1010: return L"VAXEE E1 Wireless";
        case 0x1011: return L"ZYGEN NP-01S V2 Wireless";
        case 0x1012: return L"VAXEE XE V2 / NP-01 Ergo";
        case 0x1013: return L"ZYGEN NP-01S Ergo Wireless";
        default: return L"";
    }
}

struct DeviceInfo {
    std::wstring path;
    uint16_t vid = 0;
    uint16_t pid = 0;
    uint16_t version = 0;
    uint16_t feature_len = 64;
    std::wstring product;

    bool is_dongle() const { return is_dongle_pid(pid); }
    int hardware_max_hz() const { return is_dongle() ? dongle_max_hz(pid) : 1000; }
    std::wstring connection_label() const { return dongle_label(pid); }
    std::wstring display_name() const {
        auto m = mouse_name_from_pid(pid);
        if (!m.empty()) return m;
        if (is_dongle()) return dongle_label(pid);
        if (!product.empty()) return product;
        return L"VAXEE Mouse";
    }
};

struct MouseState {
    bool has_device = false;
    DeviceInfo device;
    bool online = false;
    uint16_t mouse_pid = 0;
    std::wstring model_name;
    std::wstring firmware_version;
    int battery_percent = -1;
    int voltage_mv = 0;
    bool charging = false;
    int polling_hz = 0;
    int has_tracking = 0; // 1 if valid
    bool competitive_mode = false;
    bool motion_sync = false;
    int tracking_len = 1;
    int active_dpi_stage = 2;
    bool has_dpi_flags = false;
    uint8_t dpi_flags[4] = {0, 1, 0, 0};
    int dpi_stages[5] = {0, 0, 0, 0, 0}; // 1..4
    int current_dpi = 0;
    std::wstring error;
};

inline std::vector<DeviceInfo> enumerate_devices() {
    std::vector<DeviceInfo> out;
    auto& api = HidApi::get();
    if (!api.loaded) return out;

    GUID guid = {0x4D1E55B2, 0xF16F, 0x11CF, {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}};
    std::vector<wchar_t> multi;
    for (int attempt = 0; attempt < 4; ++attempt) {
        ULONG sz = 0;
        DWORD cr = api.CM_Get_Device_Interface_List_SizeW(&sz, &guid, nullptr, 0);
        if (cr != 0 || sz == 0) return out;
        multi.assign(sz, 0);
        cr = api.CM_Get_Device_Interface_ListW(&guid, nullptr, multi.data(), sz, 0);
        if (cr == 0) break;
        if (cr != 0x1A) return out;
    }

    const wchar_t* p = multi.data();
    while (*p) {
        std::wstring path(p);
        p += path.size() + 1;

        std::wstring low = path;
        for (auto& ch : low) if (ch >= L'A' && ch <= L'Z') ch = (wchar_t)(ch - L'A' + L'a');
        if (low.find(L"vid_3057") == std::wstring::npos) continue;

        HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        HidApi::HIDD_ATTRIBUTES attrs{};
        attrs.Size = sizeof(attrs);
        if (api.HidD_GetAttributes(h, &attrs) && attrs.VendorID == VID) {
            void* pp = nullptr;
            if (api.HidD_GetPreparsedData(h, &pp)) {
                HidApi::HIDP_CAPS caps{};
                LONG st = api.HidP_GetCaps(pp, &caps);
                api.HidD_FreePreparsedData(pp);
                if (st == 0x00110000 && caps.UsagePage == USAGE_PAGE && caps.Usage == USAGE && caps.FeatureReportByteLength >= 64) {
                    wchar_t prod[128] = {};
                    if (api.HidD_GetProductString) {
                        api.HidD_GetProductString(h, prod, sizeof(prod));
                    }
                    DeviceInfo d;
                    d.path = path;
                    d.vid = attrs.VendorID;
                    d.pid = attrs.ProductID;
                    d.version = attrs.VersionNumber;
                    d.feature_len = caps.FeatureReportByteLength;
                    d.product = prod;
                    out.push_back(std::move(d));
                }
            }
        }
        CloseHandle(h);
    }

    std::sort(out.begin(), out.end(), [](const DeviceInfo& a, const DeviceInfo& b) {
        if (a.is_dongle() != b.is_dongle()) return !a.is_dongle();
        if (a.hardware_max_hz() != b.hardware_max_hz()) return a.hardware_max_hz() > b.hardware_max_hz();
        return a.pid < b.pid;
    });
    return out;
}

inline HANDLE open_rw(const DeviceInfo& dev) {
    return CreateFileW(dev.path.c_str(), GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
}

inline bool xact_handle(HANDLE h, uint16_t flen, const uint8_t* req_data, size_t req_len,
                        std::vector<uint8_t>& resp, DWORD wait_ms = 90) {
    auto& api = HidApi::get();
    if (!api.loaded || h == INVALID_HANDLE_VALUE || flen < 64) return false;
    std::vector<uint8_t> buf(flen, 0);
    memcpy(buf.data(), req_data, std::min<size_t>(req_len, flen));
    if (!api.HidD_SetFeature(h, buf.data(), flen)) return false;
    Sleep(wait_ms);
    resp.assign(flen, 0);
    resp[0] = REPORT_ID;
    if (!api.HidD_GetFeature(h, resp.data(), flen)) return false;
    return true;
}

inline bool query_read(HANDLE h, uint16_t flen, uint8_t cmd, int sub, std::vector<uint8_t>& resp, int attempts = 2) {
    uint8_t req[6] = {REPORT_ID, HEADER, cmd, RW_READ, 0x01, 0x00};
    size_t len = 5;
    if (sub >= 0) {
        req[5] = (uint8_t)sub;
        len = 6;
    }
    auto& api = HidApi::get();
    if (!api.loaded || h == INVALID_HANDLE_VALUE || flen < 64) return false;
    std::vector<uint8_t> buf(flen, 0);
    memcpy(buf.data(), req, std::min<size_t>(len, flen));

    static constexpr DWORD poll_waits[] = {30, 40, 60, 80};
    for (int i = 0; i < attempts; ++i) {
        if (api.HidD_SetFeature(h, buf.data(), flen)) {
            for (DWORD w : poll_waits) {
                Sleep(w);
                resp.assign(flen, 0);
                resp[0] = REPORT_ID;
                if (api.HidD_GetFeature(h, resp.data(), flen) &&
                    resp.size() >= 6 && resp[1] == HEADER && resp[2] == cmd && resp[3] == RW_READ) {
                    return true;
                }
            }
        }
        if (i + 1 < attempts) Sleep(120);
    }
    return false;
}

inline bool write_single(const DeviceInfo& dev, uint8_t cmd, const uint8_t* data, uint8_t data_len,
                         DWORD settle_ms = 350, int retries = 2) {
    uint8_t req[16] = {};
    req[0] = REPORT_ID;
    req[1] = HEADER;
    req[2] = cmd;
    req[3] = RW_WRITE;
    req[4] = data_len;
    if (data_len > 0 && data_len <= 10) memcpy(req + 5, data, data_len);

    for (int i = 0; i < retries; ++i) {
        HANDLE h = open_rw(dev);
        if (h == INVALID_HANDLE_VALUE) {
            Sleep(180);
            continue;
        }
        std::vector<uint8_t> resp;
        bool ok = xact_handle(h, dev.feature_len, req, 5 + data_len, resp, 105);
        CloseHandle(h);
        if (ok && resp.size() >= 6 && resp[1] == HEADER && resp[2] == cmd && resp[3] == RW_ACK && resp[5] == 0x01) {
            if (settle_ms > 0) Sleep(settle_ms);
            return true;
        }
        if (i + 1 < retries) Sleep(220);
    }
    return false;
}

inline int rate_to_index(int hz) {
    for (int i = 0; i < (int)POLLING_RATES.size(); ++i) {
        if (POLLING_RATES[i] == hz) return i + 1;
    }
    return 0;
}

inline int index_to_rate(int idx) {
    if (idx >= 1 && idx <= (int)POLLING_RATES.size()) return POLLING_RATES[idx - 1];
    return 0;
}

inline MouseState read_mouse_state(const DeviceInfo& dev) {
    MouseState st;
    st.has_device = true;
    st.device = dev;
    st.model_name = dev.display_name();

    HANDLE h = open_rw(dev);
    if (h == INVALID_HANDLE_VALUE) {
        st.error = L"无法打开鼠标 HID 接口（可能被占用）";
        return st;
    }

    std::vector<uint8_t> bat, chg, r;
    bool got_bat = query_read(h, dev.feature_len, CMD_BATTERY, -1, bat, 3);
    bool got_chg = got_bat && query_read(h, dev.feature_len, CMD_CHARGING, -1, chg, 2);
    bool got_rate = false;
    if (got_bat && !got_chg) {
        got_rate = query_read(h, dev.feature_len, CMD_POLLING_RATE, -1, r, 2);
    }
    if (!got_bat || (!got_chg && !got_rate)) {
        CloseHandle(h);
        st.error = L"鼠标未响应（可能处于休眠状态，请移动鼠标后刷新）";
        return st;
    }

    st.online = true;
    st.battery_percent = std::min(100, (int)bat[5] * 5);
    int mv = (int)bat[6] | ((int)bat[7] << 8);
    if (mv >= 2500 && mv <= 4600) st.voltage_mv = mv;
    if (got_chg) st.charging = chg[5] != 0;
    if (got_rate) st.polling_hz = index_to_rate(r[5]);

    if (query_read(h, dev.feature_len, CMD_FIRMWARE, -1, r, 1) && r[4] >= 2) {
        uint16_t fw = (uint16_t)r[5] | ((uint16_t)r[6] << 8);
        wchar_t buf[32];
        swprintf_s(buf, L"v%u.%02X", fw >> 8, fw & 0xFF);
        st.firmware_version = buf;
    }

    if (query_read(h, dev.feature_len, CMD_MOUSE_PID, -1, r, 1) && r[4] >= 2) {
        uint16_t mpid = (uint16_t)r[5] | ((uint16_t)r[6] << 8);
        if (mpid) {
            st.mouse_pid = mpid;
            auto nm = mouse_name_from_pid(mpid);
            if (!nm.empty()) st.model_name = nm;
        }
    }

    if (st.polling_hz == 0 && query_read(h, dev.feature_len, CMD_POLLING_RATE, -1, r, 2)) {
        st.polling_hz = index_to_rate(r[5]);
    }

    if (query_read(h, dev.feature_len, CMD_TRACKING_MODE, -1, r, 2)) {
        if (r[4] == 2 && r.size() >= 7) {
            st.has_tracking = 1;
            st.tracking_len = 2;
            st.competitive_mode = r[5] != 0;
            st.motion_sync = r[6] != 0;
        } else if (r[5] >= 1 && r[5] <= 4) {
            st.has_tracking = 1;
            st.tracking_len = 1;
            st.competitive_mode = (r[5] == 1 || r[5] == 3);
            st.motion_sync = (r[5] == 3 || r[5] == 4);
        }
    }

    if (query_read(h, dev.feature_len, CMD_ACTIVE_DPI_STAGE, -1, r, 1) && r[5] >= 1 && r[5] <= 4) {
        st.active_dpi_stage = r[5];
    }

    if (query_read(h, dev.feature_len, CMD_DPI_STAGE_FLAGS, -1, r, 1) && r[4] == 4) {
        st.has_dpi_flags = true;
        memcpy(st.dpi_flags, &r[5], 4);
    }

    bool any_dpi = false;
    for (int s = 1; s <= 4; ++s) {
        if (query_read(h, dev.feature_len, CMD_DPI_STAGE, s, r, 1) && r[4] >= 3 && r[5] == s) {
            int val = (int)r[6] | ((int)r[7] << 8);
            if (val >= 50 && val <= 30000) {
                st.dpi_stages[s] = val;
                any_dpi = true;
            }
        }
    }
    if (any_dpi) {
        if (st.dpi_stages[st.active_dpi_stage] > 0) {
            st.current_dpi = st.dpi_stages[st.active_dpi_stage];
        } else {
            for (int s = 1; s <= 4; ++s) {
                if (st.dpi_stages[s] > 0) { st.current_dpi = st.dpi_stages[s]; break; }
            }
        }
    }

    CloseHandle(h);
    return st;
}

// Fast background tray poll: only reads battery + charging on an already-known device handle.
// Returns false if the device handle could not be opened (caller should re-enumerate).
inline bool read_battery_quick(const MouseState& prev, MouseState& out) {
    if (!prev.has_device || prev.device.path.empty()) return false;
    HANDLE h = open_rw(prev.device);
    if (h == INVALID_HANDLE_VALUE) return false;

    out = prev;
    out.error.clear();

    std::vector<uint8_t> bat, chg, r;
    bool got_bat = query_read(h, prev.device.feature_len, CMD_BATTERY, -1, bat, 3);
    bool got_chg = got_bat && query_read(h, prev.device.feature_len, CMD_CHARGING, -1, chg, 2);
    bool got_rate = false;
    if (got_bat && !got_chg) {
        got_rate = query_read(h, prev.device.feature_len, CMD_POLLING_RATE, -1, r, 2);
    }
    CloseHandle(h);

    if (!got_bat || (!got_chg && !got_rate)) {
        out.online = false;
        out.battery_percent = -1;
        out.voltage_mv = 0;
        out.charging = false;
        out.error = L"鼠标未响应（可能处于休眠状态，请移动鼠标后刷新）";
        return true;
    }

    out.online = true;
    out.battery_percent = std::min(100, (int)bat[5] * 5);
    int mv = (int)bat[6] | ((int)bat[7] << 8);
    if (mv >= 2500 && mv <= 4600) out.voltage_mv = mv;
    if (got_chg) out.charging = chg[5] != 0;
    if (got_rate) out.polling_hz = index_to_rate(r[5]);
    return true;
}

inline bool set_tracking_mode(const DeviceInfo& dev, bool comp, bool msync, int tracking_len) {
    uint8_t data[2] = {};
    uint8_t len = 1;
    if (tracking_len == 2) {
        data[0] = comp ? 1 : 0;
        data[1] = msync ? 1 : 0;
        len = 2;
    } else {
        if (comp && !msync) data[0] = 1;
        else if (!comp && !msync) data[0] = 2;
        else if (comp && msync) data[0] = 3;
        else data[0] = 4;
    }
    return write_single(dev, CMD_TRACKING_MODE, data, len, 380, 2);
}

inline bool set_polling_rate(const DeviceInfo& dev, int hz, const MouseState& cur, std::wstring& msg) {
    int idx = rate_to_index(hz);
    if (!idx) { msg = L"不支持的回报率"; return false; }
    if (hz > dev.hardware_max_hz()) {
        msg = L"当前连接模式不支持该回报率";
        return false;
    }
    bool auto_comp = false;
    if (dev.is_dongle() && hz > 1000 && cur.has_tracking && !cur.competitive_mode) {
        if (!set_tracking_mode(dev, true, cur.motion_sync, cur.tracking_len)) {
            msg = L"自动开启竞技模式失败";
            return false;
        }
        auto_comp = true;
    }
    uint8_t b = (uint8_t)idx;
    if (!write_single(dev, CMD_POLLING_RATE, &b, 1, 380, 2)) {
        msg = L"写入回报率失败，请确认鼠标已唤醒";
        return false;
    }
    wchar_t buf[96];
    if (auto_comp) swprintf_s(buf, L"已自动开启竞技模式并切换至 %d Hz", hz);
    else swprintf_s(buf, L"回报率已切换为 %d Hz", hz);
    msg = buf;
    return true;
}

inline bool set_current_dpi(const DeviceInfo& dev, int dpi, const MouseState& cur, std::wstring& msg) {
    dpi = ((dpi + 25) / 50) * 50;
    dpi = std::max(100, std::min(26000, dpi));
    uint8_t lo = (uint8_t)(dpi & 0xFF);
    uint8_t hi = (uint8_t)((dpi >> 8) & 0xFF);

    for (int s = 1; s <= 4; ++s) {
        if (cur.dpi_stages[s] == dpi) continue;
        uint8_t d[3] = {(uint8_t)s, lo, hi};
        if (!write_single(dev, CMD_DPI_STAGE, d, 3, 100, 2)) {
            msg = L"写入 DPI 失败";
            return false;
        }
    }
    uint8_t d0[3] = {0, lo, hi};
    write_single(dev, CMD_DPI_STAGE, d0, 3, 90, 1);

    uint8_t stage = (uint8_t)((cur.active_dpi_stage >= 1 && cur.active_dpi_stage <= 4) ? cur.active_dpi_stage : 2);
    bool ok_act = write_single(dev, CMD_ACTIVE_DPI_STAGE, &stage, 1, 110, 2);

    uint8_t flags[4] = {0, 0, 0, 0};
    if (cur.has_dpi_flags) memcpy(flags, cur.dpi_flags, 4);
    else flags[stage - 1] = 1;
    write_single(dev, CMD_DPI_STAGE_FLAGS, flags, 4, 100, 1);

    if (!ok_act) {
        msg = L"写入完成，但激活传感器档位失败";
        return false;
    }
    wchar_t buf[64];
    swprintf_s(buf, L"当前灵敏度已生效：%d DPI", dpi);
    msg = buf;
    return true;
}

inline std::wstring read_diagnostics_text(const DeviceInfo& dev) {
    std::wstring text;
    wchar_t head[256];
    swprintf_s(head, L"Device: %ls (%ls)\r\nVID: 0x%04X  PID: 0x%04X  Ver: 0x%04X\r\n\r\n=== Read-Only Registers ===\r\n",
               dev.display_name().c_str(), dev.connection_label().c_str(), dev.vid, dev.pid, dev.version);
    text += head;

    HANDLE h = open_rw(dev);
    if (h == INVALID_HANDLE_VALUE) return text + L"(open failed)";
    for (uint8_t cmd = 0x01; cmd <= 0x10; ++cmd) {
        std::vector<uint8_t> r;
        wchar_t line[128];
        if (query_read(h, dev.feature_len, cmd, -1, r, 1)) {
            swprintf_s(line, L"0x%02X: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X\r\n",
                       cmd, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9]);
        } else {
            swprintf_s(line, L"0x%02X: (no response)\r\n", cmd);
        }
        text += line;
    }
    CloseHandle(h);
    return text;
}

} // namespace vaxee

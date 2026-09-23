#include "MD01Status.h"
#include <windows.h>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>
#include <iostream>

namespace MD01Status {

    namespace {
        HANDLE hSerial = INVALID_HANDLE_VALUE;
        std::thread pollThread;
        std::atomic<bool> running{ false };
        std::atomic<bool> linkAlive{ false };

        std::mutex posMutex;
        bool havePosition = false;
        double lastAz = 0.0;
        double lastEl = 0.0;

        std::mutex cbMutex;
        std::function<void(double, double)> onUpdate;

        std::mutex ioMutex;

        constexpr BYTE START_BYTE = 0x57; 
        constexpr BYTE END_BYTE   = 0x20; 
        constexpr BYTE K_STATUS   = 0x1F; 

        bool OpenPort(const std::string& portName, int baudRate) {
            std::string path = portName;
            if (path.rfind("\\\\.\\", 0) != 0) {
                path = "\\\\.\\" + path;
            }

            hSerial = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                   0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (hSerial == INVALID_HANDLE_VALUE) {
                std::cerr << "[MD01Status] Failed to open " << portName
                          << ", error=" << GetLastError() << std::endl;
                return false;
            }

            DCB dcb = { 0 };
            dcb.DCBlength = sizeof(dcb);
            if (!GetCommState(hSerial, &dcb)) {
                std::cerr << "[MD01Status] GetCommState failed" << std::endl;
                CloseHandle(hSerial);
                hSerial = INVALID_HANDLE_VALUE;
                return false;
            }
            dcb.BaudRate = baudRate;
            dcb.ByteSize = 8;
            dcb.Parity   = NOPARITY;
            dcb.StopBits = ONESTOPBIT;
            dcb.fBinary  = TRUE;
            dcb.fParity  = FALSE;
            if (!SetCommState(hSerial, &dcb)) {
                std::cerr << "[MD01Status] SetCommState failed" << std::endl;
                CloseHandle(hSerial);
                hSerial = INVALID_HANDLE_VALUE;
                return false;
            }

            COMMTIMEOUTS timeouts = { 0 };
            timeouts.ReadIntervalTimeout = 50;
            timeouts.ReadTotalTimeoutConstant = 1000;
            timeouts.ReadTotalTimeoutMultiplier = 10;
            timeouts.WriteTotalTimeoutConstant = 1000;
            timeouts.WriteTotalTimeoutMultiplier = 10;
            SetCommTimeouts(hSerial, &timeouts);

            PurgeComm(hSerial, PURGE_RXCLEAR | PURGE_TXCLEAR);
            return true;
        }

        void ClosePort() {
            if (hSerial != INVALID_HANDLE_VALUE) {
                CloseHandle(hSerial);
                hSerial = INVALID_HANDLE_VALUE;
            }
        }

        bool QueryStatus(double& az, double& el) {
            std::lock_guard<std::mutex> lock(ioMutex);
            if (hSerial == INVALID_HANDLE_VALUE) return false;

            BYTE cmd[13] = { 0 };
            cmd[0]  = START_BYTE;
            cmd[11] = K_STATUS;
            cmd[12] = END_BYTE;

            DWORD written = 0;
            if (!WriteFile(hSerial, cmd, sizeof(cmd), &written, nullptr) ||
                written != sizeof(cmd)) {
                return false;
            }

            BYTE resp[12] = { 0 };
            DWORD readTotal = 0;
            while (readTotal < sizeof(resp)) {
                DWORD readNow = 0;
                if (!ReadFile(hSerial, resp + readTotal,
                               sizeof(resp) - readTotal, &readNow, nullptr)) {
                    return false;
                }
                if (readNow == 0) break;
                readTotal += readNow;
            }
            if (readTotal != sizeof(resp)) return false;
            if (resp[0] != START_BYTE || resp[11] != END_BYTE) return false;

            double h1 = resp[1], h2 = resp[2], h3 = resp[3], h4 = resp[4];
            double v1 = resp[6], v2 = resp[7], v3 = resp[8], v4 = resp[9];
            az = h1 * 100 + h2 * 10 + h3 + h4 / 10.0 - 360.0;
            el = v1 * 100 + v2 * 10 + v3 + v4 / 10.0 - 360.0;
            return true;
        }

        void PollLoop(int pollIntervalMs) {
            while (running) {
                double az = 0, el = 0;
                if (QueryStatus(az, el)) {
                    linkAlive = true;
                    {
                        std::lock_guard<std::mutex> lock(posMutex);
                        lastAz = az;
                        lastEl = el;
                        havePosition = true;
                    }
                    std::function<void(double, double)> cb;
                    {
                        std::lock_guard<std::mutex> lock(cbMutex);
                        cb = onUpdate;
                    }
                    if (cb) cb(az, el);
                } else {
                    linkAlive = false;
                    std::cerr << "[MD01Status] Status query failed (no/garbled response)"
                              << std::endl;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(pollIntervalMs));
            }
        }
    }

    bool Start(const std::string& portName, int baudRate, int pollIntervalMs) {
        if (running) return true;
        if (!OpenPort(portName, baudRate)) return false;

        running = true;
        pollThread = std::thread(PollLoop, pollIntervalMs);
        return true;
    }

    void Stop() {
        running = false;
        if (pollThread.joinable()) pollThread.join();
        ClosePort();
    }

    bool GetCurrentPosition(double& azimuth, double& elevation) {
        std::lock_guard<std::mutex> lock(posMutex);
        if (!havePosition) return false;
        azimuth = lastAz;
        elevation = lastEl;
        return true;
    }

    bool IsLinkAlive() {
        return linkAlive;
    }

    void SetOnPositionUpdate(std::function<void(double, double)> callback) {
        std::lock_guard<std::mutex> lock(cbMutex);
        onUpdate = std::move(callback);
    }

}

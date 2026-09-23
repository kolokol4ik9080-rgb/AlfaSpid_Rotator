
#include "DDEServer.h" 
#include <windows.h>
#include <ddeml.h>
#include <iostream>
#include <string>
#include <mutex>
#include <queue>
#include <thread>
#include <condition_variable>
#include <atomic>
#include <chrono>

namespace DDEServer {

    DWORD idInst = 0;
    HSZ hszService = 0;
    HSZ hszTopic = 0;
    HSZ hszItem = 0;

    std::mutex dataMutex;
    std::queue<std::string> dataQueue;
    std::string currentData;

    std::thread msgThread;
    std::atomic<bool> running{ false };
    std::condition_variable cv;
    std::mutex cvMutex;
    DWORD messageThreadId = 0;

    std::string HszToString(HSZ hsz) {
        if (!hsz) return "(null)";
        char buf[256] = { 0 };
        DdeQueryStringA(idInst, hsz, buf, sizeof(buf), CP_WINANSI);
        return std::string(buf);
    }

    HDDEDATA CALLBACK DdeCallback(UINT uType, UINT uFmt, HCONV hConv, HSZ hsz1, HSZ hsz2, HDDEDATA hData, ULONG_PTR, ULONG_PTR)
    {
        switch (uType) {
        case XTYP_CONNECT:
            std::cout << "[DDE] XTYP_CONNECT | topic=" << HszToString(hsz1)
                << " | service=" << HszToString(hsz2) << std::endl;
            return (HDDEDATA)TRUE;

        case XTYP_CONNECT_CONFIRM:
            std::cout << "[DDE] XTYP_CONNECT_CONFIRM | topic=" << HszToString(hsz1)
                << " | item=" << HszToString(hsz2) << std::endl;
            break;

        case XTYP_ADVSTART:
            std::cout << "[DDE] XTYP_ADVSTART | topic=" << HszToString(hsz1)
                << " | item=" << HszToString(hsz2) << std::endl;
            return (HDDEDATA)TRUE;

        case XTYP_ADVREQ:
            std::cout << "[DDE] XTYP_ADVREQ | topic=" << HszToString(hsz1)
                << " | item=" << HszToString(hsz2) << std::endl;
            if (uFmt == CF_TEXT && hsz2 == hszItem) {
                std::lock_guard<std::mutex> lock(dataMutex);
                return DdeCreateDataHandle(idInst,
                    (LPBYTE)currentData.c_str(),
                    (DWORD)currentData.size() + 1,
                    0, hsz2, CF_TEXT, 0);
            }
            break;

        case XTYP_REQUEST:
            std::cout << "[DDE] XTYP_REQUEST | topic=" << HszToString(hsz1)
                << " | item=" << HszToString(hsz2) << std::endl;
            if (uFmt == CF_TEXT && hsz2 == hszItem) {
                std::lock_guard<std::mutex> lock(dataMutex);
                //currentData = "";
                return DdeCreateDataHandle(idInst,
                    (LPBYTE)currentData.c_str(),
                    (DWORD)currentData.size() + 1,
                    0, hsz2, CF_TEXT, 0);
            }
            break;

        case XTYP_ADVSTOP:
            std::cout << "[DDE] XTYP_ADVSTOP | topic=" << HszToString(hsz1)
                << " | item=" << HszToString(hsz2) << std::endl;
            break;

        default:
            std::cout << "[DDE] Other event: " << uType
                << " | hsz1=" << HszToString(hsz1)
                << " | hsz2=" << HszToString(hsz2) << std::endl;
        }

        return 0;
    }

    // ---- обработка очереди и отправка ADV (вызвать ТОЛЬКО из DDE-потока) ----
    void processQueueAndNotify() {
        std::string newData;
        {
            std::lock_guard<std::mutex> lock(dataMutex);
            if (!dataQueue.empty()) {
                newData = dataQueue.front();
                dataQueue.pop();
            }
        }
        if (!newData.empty()) {
            currentData = newData;
            std::cout << "[SERVER] New data: " << currentData << std::endl;

            if (!DdePostAdvise(idInst, hszTopic, hszItem)) {
                std::cerr << "[DDE] DdePostAdvise failed" << std::endl;
            }
            else {
                std::cout << "[DDE] Advise posted" << std::endl;
            }
        }
    }

    // ---- функция инициализации DDE и регистрации сервиса (выполняется в потоке сообщений) ----
    bool ThreadInitAndRegister(const std::string& service, const std::string& topic, const std::string& item) {
        UINT initRes = DdeInitializeA(&idInst, DdeCallback,
            APPCLASS_STANDARD | CBF_FAIL_EXECUTES |
            CBF_FAIL_POKES | CBF_SKIP_REGISTRATIONS,
            0);
        if (initRes != DMLERR_NO_ERROR) {
            std::cerr << "[DDE] DdeInitialize failed, code=" << initRes << std::endl;
            return false;
        }

        hszService = DdeCreateStringHandleA(idInst, service.c_str(), CP_WINANSI);
        hszTopic = DdeCreateStringHandleA(idInst, topic.c_str(), CP_WINANSI);
        hszItem = DdeCreateStringHandleA(idInst, item.c_str(), CP_WINANSI);

        if (!hszService || !hszTopic || !hszItem) {
            std::cerr << "[DDE] DdeCreateStringHandleA failed" << std::endl;
            DdeUninitialize(idInst);
            idInst = 0;
            return false;
        }

        if (!DdeNameService(idInst, hszService, 0, DNS_REGISTER)) {
            std::cerr << "[DDE] DdeNameService failed" << std::endl;
            // освобождаем строки перед выходом
            if (hszService) { DdeFreeStringHandle(idInst, hszService); hszService = 0; }
            if (hszTopic) { DdeFreeStringHandle(idInst, hszTopic);   hszTopic = 0; }
            if (hszItem) { DdeFreeStringHandle(idInst, hszItem);    hszItem = 0; }
            DdeUninitialize(idInst);
            idInst = 0;
            return false;
        }
        {
            std::lock_guard<std::mutex> lock(dataMutex);
            std::queue<std::string> emptyQueue;
            std::swap(dataQueue, emptyQueue);
            currentData.clear();
            currentData = "";
        }
        std::cout << "[SERVER] DDE service registered: " << service
            << " | topic=" << topic
            << " | item=" << item << std::endl;

        return true;
    }

    // ---- очистка ресурсов
    void ThreadUninit() {
        if (hszService) { DdeNameService(idInst, hszService, 0, DNS_UNREGISTER); }
        if (hszService) { DdeFreeStringHandle(idInst, hszService); hszService = 0; }
        if (hszTopic) { DdeFreeStringHandle(idInst, hszTopic);   hszTopic = 0; }
        if (hszItem) { DdeFreeStringHandle(idInst, hszItem);    hszItem = 0; }

        if (idInst) {
            DdeUninitialize(idInst);
            idInst = 0;
        }
        std::cout << "[SERVER] DDE uninitialized (thread exit)" << std::endl;
    }

    // ---- основной цикл потока сообщений (в нём и DDE) ----
    void MessageThreadMain(const std::string service, const std::string topic, const std::string item) {
        messageThreadId = GetCurrentThreadId();

        if (!ThreadInitAndRegister(service, topic, item)) {
            std::cerr << "[DDE THREAD] Init/register failed, exiting thread." << std::endl;
            running = false;
            return;
        }
        MSG msg;
        while (running) {
            // Обрабатываем все ожидающие сообщения (не блокирующе)
            while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    std::cout << "[DDE THREAD] WM_QUIT received" << std::endl;
                    running = false;
                    break;
                }
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            {
                std::unique_lock<std::mutex> lk(cvMutex);
                cv.wait_for(lk, std::chrono::milliseconds(20));
            }
            // После пробуждения — пытаемся обработать очередь. DdePostAdvise нужно вызывать в том же потоке.
            processQueueAndNotify();
        }
        // При выходе — очистка ресурсов DDE
        ThreadUninit();
    }

    // ---------------- Public API ----------------

    // Start: запускает поток, где выполняется DDE и цикл сообщений.
    // Возвращает true при успешном запуске.
    bool Start(const std::string& service,
        const std::string& topic,
        const std::string& item)
    {
        if (running) {
            std::cout << "[SERVER] Already running" << std::endl;
            return true;
        }

        running = true;

        // Запускаем поток, в котором будет вызван DdeInitialize и цикл сообщений
        msgThread = std::thread([service, topic, item]() {
            try {
                MessageThreadMain(service, topic, item);
            }
            catch (const std::exception& ex) {
                std::cerr << "[DDE THREAD] exception: " << ex.what() << std::endl;
            }
            catch (...) {
                std::cerr << "[DDE THREAD] unknown exception" << std::endl;
            }
            });

        // Ждём пока поток установит messageThreadId
        // (не критично — Stop использует running + PostThreadMessage по id, но если id не установлен - просто используем notify)
        for (int i = 0; i < 50 && messageThreadId == 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        std::cout << "[SERVER] Message thread started, tid=" << messageThreadId << std::endl;
        return true;
    }

    // PushData: безопасно добавляет данные в очередь и сигналит потоку сообщений
    void PushData(const std::string& satName, double azimuth, double elevation) {
        std::string data = /*"SN" + satName +*/
            " AZ" + std::to_string(azimuth) +
            " EL" + std::to_string(elevation);

        {
            std::lock_guard<std::mutex> lock(dataMutex);
            dataQueue.push(data);
        }
        // Сигналим поток сообщений — он сразу обработает очередь (вызовет DdePostAdvise).
        cv.notify_one();
    }

    // Stop:  завершиться завершает поток и дожидается join
    void Stop() {
        if (!running) {
            std::cout << "[SERVER] Not running" << std::endl;
            return;
        }

        running = false;
        cv.notify_one();

        // Если у нас есть id потока — посылаем WM_QUIT в его очередь сообщений
        if (messageThreadId != 0) {
            if (!PostThreadMessage(messageThreadId, WM_QUIT, 0, 0)) {
                std::cerr << "[SERVER] PostThreadMessage(WM_QUIT) failed, code=" << GetLastError() << std::endl;
            }
        }

        // Дождаться завершения потока
        if (msgThread.joinable()) {
            msgThread.join();
        }

        messageThreadId = 0;
        std::cout << "[SERVER] Stopped" << std::endl;
    }

} // namespace DDEServer
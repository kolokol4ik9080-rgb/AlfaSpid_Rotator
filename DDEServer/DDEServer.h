#pragma once
#include <string>

namespace DDEServer {

    // Инициализация DDE
    bool Init();
    bool Start(const std::string& service,
               const std::string& topic,
               const std::string& item);
    // Регистрация сервиса, топика и item
    bool ConnectService(const std::string& service,
                        const std::string& topic,
                        const std::string& item);

    // Отправка данных клиентам
    void PushData(const std::string& satName, double azimuth, double elevation);

    // Обработка сообщений (для цикла GetMessage)
    void ProcessMessageLoop();
    void processQueueAndNotify();
    void StopTimer();
    // Завершение работы DDE
    void Uninit();
    void Stop() ;

} // namespace DDEServer

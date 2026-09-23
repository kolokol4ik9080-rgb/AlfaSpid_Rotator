#include "DDEServer/DDEServer.h"
#include "MD01Status/MD01Status.h"
#include <chrono>
#include <thread>
#include <fstream>
#include <sstream>
#include <iostream>

int main() {
    MD01Status::SetOnPositionUpdate([](double az, double el) {
        std::cout << "[MD01] Current position: AZ=" << az << " EL=" << el << std::endl;
        });
    MD01Status::Start("COM5", 600, 1000);
    // Запускаем DDE-сервер
    DDEServer::Start("orbitron", "tracking", "TrackingDataEx");
    std::this_thread::sleep_for(std::chrono::seconds(5));
    // Кладём данные — PushData 

    //DDEServer::PushData("SAT-1", 12.34, 56.78);
    for (int i = 0; i < 50; i++) {
        DDEServer::PushData("GONETS-111", 180 + i, -0.0 + i);
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
    std::this_thread::sleep_for(std::chrono::seconds(2));

    DDEServer::PushData("SAT-2", 98.76, 54.32);

    std::this_thread::sleep_for(std::chrono::seconds(2));

    // Работаем через файл
    std::ifstream infile("data.txt");
    if (!infile) {
        std::cerr << "Failed to open data.txt" << std::endl;
        DDEServer::Stop();
        return -1;
    }
    std::string line;
    while (std::getline(infile, line)) {
        if (line.empty()) continue;

        std::istringstream iss(line);
        std::string satName;
        double azimuth = 0.0;
        double elevation = 0.0;

        if (!(iss >> satName >> azimuth >> elevation)) {
            std::cerr << "Malformed line: " << line << std::endl;
            continue;
        }
        DDEServer::PushData(satName, azimuth, elevation);
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
    DDEServer::Stop();
    MD01Status::Stop();

    return 0;
}

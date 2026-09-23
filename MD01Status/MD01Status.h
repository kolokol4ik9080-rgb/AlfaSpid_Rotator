#pragma once
#include <string>
#include <functional>

namespace MD01Status {

    bool Start(const std::string& portName,
               int baudRate = 600,
               int pollIntervalMs = 1000);

    void Stop();

    bool GetCurrentPosition(double& azimuth, double& elevation);

    bool IsLinkAlive();

    void SetOnPositionUpdate(std::function<void(double az, double el)> callback);

}

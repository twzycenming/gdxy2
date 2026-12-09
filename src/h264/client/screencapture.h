#ifndef SCREENCAPTURE_H
#define SCREENCAPTURE_H

#pragma once

namespace ScreenCaptureTool {

    class ScreenCapture {
    private:
        ScreenCapture();
        ~ScreenCapture();

    public:
        static void StartCapture();
    };

}

#endif // SCREENCAPTURE_H
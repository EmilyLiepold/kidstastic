#pragma once
#include "mock-display.h"

class TFTDisplay : public OLEDDisplay {
  public:
    void setFamilyFrame(const uint16_t *frame) { usesFamilyFrame = frame != nullptr; if (frame) pixels.assign(frame, frame + getWidth() * getHeight()); }
    bool usesFamilyFrame = false;
};

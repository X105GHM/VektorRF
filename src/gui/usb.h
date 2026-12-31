#pragma once
#include "spectrum/rates.h"
class QWidget;
class SpectrumDisplay;
bool usbSettings(QWidget* parent, Worker& worker, SpectrumDisplay* display, const Settings& initial,
                 int& profile, int& rate);

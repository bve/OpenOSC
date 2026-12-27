#pragma once
#include "openosc/ui/editors/property_list.hpp"

namespace openosc::ui {
class CvbsSetup final : public PropertyList {
public:
    const char *title() const override { return tr(TextId::CvbsSetup); }
    const char *notice() const override { return tr(TextId::CvbsSetupNotice); }
    unsigned count() const override { return 3; }
    PropertyKind kind(unsigned) const override { return PropertyKind::Action; }
    TextId nameId(unsigned row) const override {
        return row == 0 ? TextId::CvbsUseRecommended : row == 1 ? TextId::CvbsKeepCurrent : TextId::Cancel;
    }
};
}

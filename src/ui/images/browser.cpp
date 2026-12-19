#include "openosc/ui/images/browser.hpp"
#include "openosc/i18n/text.hpp"
#include "openosc/storage/layout.hpp"
#include "openosc/ui/components/menu_row.hpp"
#include <cstdio>

namespace openosc::ui {
namespace {
lv_obj_t *text(lv_obj_t *parent,const char *value,int x,int y,int width) {
    auto *label=Elements::label(parent,value,x,y);
    lv_obj_set_size(label,width,18);
    lv_label_set_long_mode(label,LV_LABEL_LONG_MODE_DOTS);
    return label;
}
}
void ImageBrowserView::list(lv_obj_t *parent,const MenuPalette &palette,const ImageList &images) {
    char count[24];
    std::snprintf(count,sizeof count,"%u/%u",images.total ? images.selected+1 : 0,images.total);
    auto *counter=text(parent,count,230,7,62);
    lv_obj_set_style_text_align(counter,LV_TEXT_ALIGN_RIGHT,0);
    if (!images.total) {
        text(parent,images.empty ? images.empty : tr(TextId::NoScreenshots),12,66,280);
        text(parent,images.location ? images.location : storage::Layout::Screenshots,12,92,280);
        return;
    }
    if (!images.thumbnail.shown) {
        for (unsigned i=0;i<images.visible && i<ImageList::Rows;++i)
            MenuRow(parent,32+i*26,24,images.names[i],images.values[i] ? images.values[i] : "",images.first+i==images.selected,palette); // Five within the menu (ScreenLayout::MenuHeight).
        return;
    }
    // With a thumbnail: the rows on the left, the selected file's waveform in a frame on the right.
    MenuRow rows[ImageList::Rows];
    for (unsigned i=0;i<images.visible && i<ImageList::Rows;++i)
        rows[i].update(parent,32+i*26,24,images.names[i],images.values[i] ? images.values[i] : "",images.first+i==images.selected,palette,MenuRow::X,162);
    constexpr int frameX=178,frameY=32,frameW=ImageList::Thumbnail::Columns+4,frameH=96;
    auto *frame=lv_obj_create(parent);
    lv_obj_remove_style_all(frame);
    lv_obj_set_pos(frame,frameX,frameY);
    lv_obj_set_size(frame,frameW,frameH);
    lv_obj_set_style_border_width(frame,1,0);
    lv_obj_set_style_border_color(frame,lv_color_hex(palette.secondary),0);
    lv_obj_set_style_border_opa(frame,LV_OPA_COVER,0);
    const auto &thumb=images.thumbnail;
    if (thumb.low && thumb.high && thumb.columns) {
        const int top=frameY+6,height=frameH-12;
        unsigned n=0;
        const unsigned columns=thumb.columns<ImageList::Thumbnail::Columns ? thumb.columns : ImageList::Thumbnail::Columns;
        for (unsigned c=0;c<columns;++c) {
            const lv_value_precise_t x=frameX+2+int(c),high=top+height-int(thumb.high[c])*height/255,low=top+height-int(thumb.low[c])*height/255;
            if (c&1) { curve_[n++]={x,low}; curve_[n++]={x,high}; }
            else { curve_[n++]={x,high}; curve_[n++]={x,low}; }
        }
        auto *line=lv_line_create(parent);
        lv_line_set_points(line,curve_,n);
        lv_obj_set_style_line_color(line,lv_color_hex(palette.accent),0);
        lv_obj_set_style_line_width(line,1,0);
    }
    if (thumb.note) {
        const bool inside=!(thumb.low && thumb.high);
        text(parent,thumb.note,frameX+(inside ? 6 : 2),inside ? frameY+38 : frameY+frameH+4,frameW-4);
    }
}
void ImageBrowserView::preview(lv_obj_t *parent,const MenuPalette &palette,const char *name,const uint16_t *pixels, bool fullSize, const char *keys) {
    lv_obj_clean(parent);
    if (!fullSize) { // The name, then what the keys do (the cards are hidden under the picture).
        const int hint = keys && *keys ? Elements::textWidth(keys) + 4 : 0;
        auto *title=text(parent,name,8,3,304-8-hint-6);
        lv_obj_set_style_text_color(title,lv_color_hex(palette.accent),0);
        if (hint) {
            auto *line=text(parent,keys,312-hint-4,3,hint);
            lv_obj_set_style_text_color(line,lv_color_hex(palette.secondary),0);
            lv_obj_set_style_text_align(line,LV_TEXT_ALIGN_RIGHT,0);
        }
    }
    bitmap_={};
    bitmap_.header.magic=LV_IMAGE_HEADER_MAGIC;
    bitmap_.header.cf=LV_COLOR_FORMAT_RGB565;
    bitmap_.header.w=fullSize ? 320 : screenshot::BitmapLayout::PreviewWidth;
    bitmap_.header.h=fullSize ? 240 : screenshot::BitmapLayout::PreviewHeight;
    bitmap_.header.stride=bitmap_.header.w*2;
    bitmap_.data_size=bitmap_.header.w*bitmap_.header.h*2;
    bitmap_.data=reinterpret_cast<const uint8_t*>(pixels);
    auto *image=lv_image_create(parent);
    lv_image_set_src(image,&bitmap_);
    lv_obj_set_pos(image,fullSize ? 0 : 32,fullSize ? 0 : 26);
}
} // namespace openosc::ui

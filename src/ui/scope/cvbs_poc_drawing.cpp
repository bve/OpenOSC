#include "openosc/ui/scope/painter.hpp"
#include "openosc/ui/scope/cvbs_poc.hpp"
#include "openosc/i18n/text.hpp"
#include "src/draw/lv_draw_private.h"
#include "openosc/ui/scope/cvbs_profile.hpp"
#include <algorithm>
#include <cstdio>
namespace openosc::plot {
namespace {
#if OPENOSC_CVBS_PROFILE
uint32_t previousDrawTicks = 0;
#endif
struct Task {
    lv_draw_sw_callback_dsc_t descriptor{};
    static void render(lv_draw_task_t *task, const lv_draw_sw_callback_dsc_t *) {
        cvbs_profile::Scope timer(cvbs_profile::Draw);
        auto *layer=task->target_layer; auto *buffer=layer->draw_buf;
        if (!buffer || buffer->header.cf != LV_COLOR_FORMAT_RGB565) return;
        const auto &area=task->area; const auto &bounds=layer->buf_area; const auto &clip=task->clip_area;
        const int width=area.x2-area.x1+1, height=area.y2-area.y1+1;
        const int left=std::max<int>({area.x1,clip.x1,bounds.x1}), right=std::min<int>({area.x2,clip.x2,bounds.x2});
        const int top=std::max<int>({area.y1,clip.y1,bounds.y1}), bottom=std::min<int>({area.y2,clip.y2,bounds.y2});
        if (left>right || top>bottom || width<=0 || width>320 || height<=0) return;
#if OPENOSC_CVBS_PROFILE
        const uint32_t started=cvbs_profile::clock();
#endif
        const bool rgb=cvbs_poc::colourActive();
        uint16_t palette[256];
        if(!rgb) for (unsigned v=0;v<256;++v) palette[v]=uint16_t((v>>3)<<11 | (v>>2)<<5 | (v>>3));
        uint8_t columns[320];
        unsigned sx=unsigned(left-area.x1)*cvbs_poc::Width/unsigned(width);
        unsigned fraction=unsigned(left-area.x1)*cvbs_poc::Width%unsigned(width);
        const unsigned whole=cvbs_poc::Width/unsigned(width), step=cvbs_poc::Width%unsigned(width);
        for(int x=left;x<=right;++x) {
            columns[x-left]=uint8_t(sx);
            sx += whole; fraction += step;
            if (fraction >= unsigned(width)) { fraction -= unsigned(width); ++sx; }
        }
        const auto *image=cvbs_poc::pixels();
        for (int y=top;y<=bottom;++y) {
            auto *dest=static_cast<uint16_t *>(lv_draw_buf_goto_xy(buffer,unsigned(left-bounds.x1),unsigned(y-bounds.y1)));
            const unsigned sy=unsigned(y-area.y1)*cvbs_poc::Height/unsigned(height);
            if(rgb) {
                const auto *row=reinterpret_cast<const uint16_t*>(image)+sy*cvbs_poc::Width;
                for(int x=left;x<=right;++x)dest[x-left]=row[columns[x-left]];
            } else {
                const auto *row=image+sy*cvbs_poc::Width;
                for(int x=left;x<=right;++x)dest[x-left]=palette[row[columns[x-left]]];
            }
        }
#if OPENOSC_CVBS_PROFILE
        previousDrawTicks=cvbs_profile::clock()-started;
#endif
    }
};
}
void Painter::cvbs() {
    if (!cvbs_poc::valid()) { text(i18n::tr(i18n::TextId::CvbsWaiting), 5, 5, palette_.readout, 220); return; }
    Task task; task.descriptor.base.dsc_size=sizeof(task); task.descriptor.render=Task::render;
    lv_draw_sw_callback(layer_, &area_, &task.descriptor);
#if OPENOSC_CVBS_PROFILE
    using namespace cvbs_profile;
    char label[100];
    // nano printf omits %f; format tenths explicitly.
    const auto tenth=[](Stage s){return unsigned(milliseconds(s)*10+.5);};
    unsigned h=tenth(Threshold),sy=tenth(Sync),k=tenth(Carrier),l=tenth(Levels);
    std::snprintf(label,sizeof label,"H%u.%u S%u.%u K%u.%u L%u.%u",h/10,h%10,sy/10,sy%10,k/10,k%10,l/10,l%10);
    text(label,5,5,palette_.readout,310);
    unsigned rd=tenth(Read),b=tenth(Burst),m=tenth(Mix),f=tenth(FilterRgb);
    std::snprintf(label,sizeof label,"R%u.%u B%u.%u M%u.%u F%u.%u",rd/10,rd%10,b/10,b%10,m/10,m%10,f/10,f%10);
    text(label,5,20,palette_.readout,310);
    unsigned y=tenth(Mono),d=0,c=tenth(Coefficients);
#ifdef __arm__
    // The draw callback runs after this label is queued; show the previous draw.
    d=SystemCoreClock ? unsigned(uint64_t(previousDrawTicks)*10000/SystemCoreClock) : 0;
#else
    d=previousDrawTicks/100000; // Host clock uses nanoseconds.
#endif
    std::snprintf(label,sizeof label,"Y%u.%u D%u.%u C%u.%u ms",y/10,y%10,d/10,d%10,c/10,c%10);
    text(label,5,35,palette_.readout,310);
#endif

}
}

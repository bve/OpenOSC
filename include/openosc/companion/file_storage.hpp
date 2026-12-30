#pragma once
#include "openosc/companion/file_wire.hpp"
#include "openosc/storage/block_journal.hpp"
#include "ff.h"

namespace openosc { class InstrumentBackend; class ApplicationController; }
namespace openosc::companion {
class FileStorage {
public:
    void admission(bool mayModify) { mayModify_ = mayModify; }
    bool expired(uint32_t now) const { return now - activity_ >= 8000; }
    bool close();
    void answer(const uint8_t *data, unsigned size, LongFrame &reply, uint32_t now, unsigned readLimit, InstrumentBackend &backend);
private:
    using Status = files::Status;
    Status perform(files::Operation operation, const uint8_t *data, unsigned size, LongFrame &reply, unsigned readLimit, InstrumentBackend &backend);
    Status install(files::Operation operation, const uint8_t *data, unsigned size, LongFrame &reply, InstrumentBackend &backend);
    Status next(LongFrame &reply);
    Status readName(unsigned offset, LongFrame &reply) const;
    Status beginUpload(uint32_t bytes);
    Status finishUpload();
    Status writeUploadData(const uint8_t *data, unsigned size);
    bool mayModify_ = false;
    bool openDirectory_ = false, download_ = false, upload_ = false, staged_ = false;
    uint32_t activity_ = 0, left_ = 0;
    unsigned stagedBytes_ = 0;
    bool bufferBlocks_ = false;
    alignas(4) uint8_t stagingBlock_[BlockJournal::BlockBytes];
    unsigned pathSize_[2]{};
    char path_[2][files::PathBytes]{};
    DIR directory_{};
    FILINFO entry_{};
    FIL file_{};
};
bool isPrivateStagingWrite(const uint8_t *data, uint32_t lba, unsigned count);
void serviceFileStorage(uint32_t now, bool mounted, bool mayModify, InstrumentBackend &backend, ApplicationController &controller);
bool suspendFileStorage();
bool releaseFileStorage();
void answerFileStorage(const uint8_t *data, unsigned size, LongFrame &reply, uint32_t now, unsigned readLimit);
}

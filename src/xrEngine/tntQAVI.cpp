#include "stdafx.h"
#pragma hdrstop

#include "tntQAVI.h"
#include "VideoTexels.h"

#pragma comment(lib, "winmm.lib")

CAviPlayerCustom::CAviPlayerCustom()
{
    alpha = nullptr;

    m_pMovieIndex = nullptr;
    m_pMovieData = nullptr;
    m_aviIC = nullptr;
    m_pDecompressedBuf = nullptr;

    memset(&m_biOutFormat, 0, sizeof(BITMAPINFOHEADER));
    memset(&m_inFormat, 0, sizeof(m_inFormat));

    m_fRate = 0.0f;
    m_fCurrentRate = 0.0f;

    m_dwFrameTotal = 0;
    m_dwFrameCurrent = 0xfffffffd; // страхуемся от 0xffffffff + 1 == 0
    m_dwFirstFrameOffset = 0;

    m_dwWidth = 0;
    m_dwHeight = 0;
}

CAviPlayerCustom::~CAviPlayerCustom()
{
    if (m_aviIC)
    {
        ICDecompressEnd(m_aviIC);
        ICClose(m_aviIC);
    }

    if (m_pDecompressedBuf)
        xr_free(m_pDecompressedBuf);

    if (m_pMovieData)
        xr_free(m_pMovieData);
    if (m_pMovieIndex)
        xr_free(m_pMovieIndex);

    xr_delete(alpha);
}

// Reads as much of a chunk as `to` holds, a file may state any size for it, and goes to the end of the chunk.
template <typename Header>
static bool read_header(HMMIO file, const MMCKINFO& chunk, Header& to)
{
    const LONG size = LONG(std::min<size_t>(chunk.cksize, sizeof(to)));
    return mmioRead(file, reinterpret_cast<HPSTR>(&to), size) == size &&
        mmioSeek(file, LONG(chunk.dwDataOffset + chunk.cksize), SEEK_SET) != -1;
}

//---------------------------------
bool CAviPlayerCustom::Load(char* fname)
{
    // Check for alpha
    string_path aname;
    strconcat(sizeof(aname), aname, fname, "_alpha");
    if (FS.exist(aname))
    {
        alpha = xr_new<CAviPlayerCustom>();
        if (!alpha->Load(aname))
            xr_delete(alpha);
    }

    // Открыть через mmioOpen( ) AVI файл
    HMMIO hmmioFile = mmioOpen(fname, nullptr, MMIO_READ /*MMIO_EXCLUSIVE*/);
    if (!hmmioFile)
    {
        return false;
    }
    const u32 fileSize = std::max<LONG>(mmioSeek(hmmioFile, 0, SEEK_END), 0);
    mmioSeek(hmmioFile, 0, SEEK_SET);

    // Найти чанк FOURCC('movi')

    MMCKINFO mmckinfoParent;
    memset(&mmckinfoParent, 0, sizeof(mmckinfoParent));
    mmckinfoParent.fccType = mmioFOURCC('A', 'V', 'I', ' ');
    MMRESULT res;
    if (MMSYSERR_NOERROR != (res = mmioDescend(hmmioFile, &mmckinfoParent, nullptr, MMIO_FINDRIFF)))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    memset(&mmckinfoParent, 0, sizeof(mmckinfoParent));
    mmckinfoParent.fccType = mmioFOURCC('h', 'd', 'r', 'l');
    if (MMSYSERR_NOERROR != (res = mmioDescend(hmmioFile, &mmckinfoParent, nullptr, MMIO_FINDLIST)))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }
    //-------------------------------------------------------------------
    //++strl
    memset(&mmckinfoParent, 0, sizeof(mmckinfoParent));
    mmckinfoParent.fccType = mmioFOURCC('s', 't', 'r', 'l');
    if (MMSYSERR_NOERROR != (res = mmioDescend(hmmioFile, &mmckinfoParent, nullptr, MMIO_FINDLIST)))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    //++strh
    memset(&mmckinfoParent, 0, sizeof(mmckinfoParent));
    mmckinfoParent.fccType = mmioFOURCC('s', 't', 'r', 'h');
    if (MMSYSERR_NOERROR != (res = mmioDescend(hmmioFile, &mmckinfoParent, nullptr, MMIO_FINDCHUNK)))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    AVIStreamHeaderCustom strh;
    memset(&strh, 0, sizeof(strh));
    if (!read_header(hmmioFile, mmckinfoParent, strh))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    AVIFileInit();
    PAVIFILE aviFile = nullptr;
    if (AVIERR_OK != AVIFileOpen(&aviFile, fname, OF_READ, nullptr))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    AVIFILEINFO aviInfo;
    memset(&aviInfo, 0, sizeof(aviInfo));
    if (AVIERR_OK != AVIFileInfo(aviFile, &aviInfo, sizeof(aviInfo)))
    {
        AVIFileRelease(aviFile);
        mmioClose(hmmioFile, 0);
        return false;
    }

    m_dwFrameTotal = aviInfo.dwLength;
    m_fCurrentRate = (float)aviInfo.dwRate / (float)aviInfo.dwScale;

    m_dwWidth = aviInfo.dwWidth;
    m_dwHeight = aviInfo.dwHeight;

    AVIFileRelease(aviFile);

    if (!m_dwWidth || !m_dwHeight || m_dwWidth > VideoTexels::LARGEST || m_dwHeight > VideoTexels::LARGEST ||
        !aviInfo.dwScale)
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    const size_t pictureSize = size_t(m_dwWidth) * m_dwHeight * 4 + 4;
    m_pDecompressedBuf = (u8*)xr_malloc(pictureSize);
    memset(m_pDecompressedBuf, 0, pictureSize);

    //++strf
    memset(&mmckinfoParent, 0, sizeof(mmckinfoParent));
    mmckinfoParent.fccType = mmioFOURCC('s', 't', 'r', 'f');
    if (MMSYSERR_NOERROR != (res = mmioDescend(hmmioFile, &mmckinfoParent, nullptr, MMIO_FINDCHUNK)))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    // получаем входной формат декомпрессора в BITMAPINFOHEADER
    if (!read_header(hmmioFile, mmckinfoParent, m_inFormat))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }
    m_inFormat.header.biSize = std::clamp<u32>(m_inFormat.header.biSize, sizeof(m_inFormat.header), sizeof(m_inFormat));

    // создаем выходной формат декомпрессора (xRGB)
    m_biOutFormat.biSize = sizeof(m_biOutFormat);
    m_biOutFormat.biBitCount = 32;
    m_biOutFormat.biCompression = BI_RGB;
    m_biOutFormat.biPlanes = 1;
    m_biOutFormat.biWidth = m_dwWidth;
    m_biOutFormat.biHeight = m_dwHeight;
    m_biOutFormat.biSizeImage = m_dwWidth * m_dwHeight * 4;

    // Найти подходящий декомпрессор
    m_aviIC = ICLocate(ICTYPE_VIDEO, 0, &m_inFormat.header, &m_biOutFormat, // ICMODE_DECOMPRESS
        ICMODE_FASTDECOMPRESS);
    if (!m_aviIC)
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    // Проинитить декомпрессор
    if (ICERR_OK != ICDecompressBegin(m_aviIC, &m_inFormat.header, &m_biOutFormat))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    //--strf
    if (MMSYSERR_NOERROR != mmioAscend(hmmioFile, &mmckinfoParent, 0))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    //--strh
    if (MMSYSERR_NOERROR != mmioAscend(hmmioFile, &mmckinfoParent, 0))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    //--strl
    if (MMSYSERR_NOERROR != mmioAscend(hmmioFile, &mmckinfoParent, 0))
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    //-------------------------------------------------------------------
    MMCKINFO mmckinfoSubchunk;
    memset(&mmckinfoSubchunk, 0, sizeof(mmckinfoSubchunk));
    mmckinfoSubchunk.fccType = mmioFOURCC('m', 'o', 'v', 'i');
    if (MMSYSERR_NOERROR != (res = mmioDescend(hmmioFile, &mmckinfoSubchunk, nullptr, MMIO_FINDLIST)) ||
        mmckinfoSubchunk.cksize <= 4 || mmckinfoSubchunk.cksize > fileSize)
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    mmioSeek(hmmioFile, mmckinfoSubchunk.dwDataOffset, SEEK_SET);
    const u32 dataSize = mmckinfoSubchunk.cksize;

    // Выделить память под сжатые данные всего клипа
    m_pMovieData = (u8*)xr_malloc(mmckinfoSubchunk.cksize);
    if (!m_pMovieData)
    {
        mmioClose(hmmioFile, 0);
        return false;
    }

    if (mmckinfoSubchunk.cksize != (DWORD)mmioRead(hmmioFile, (HPSTR)m_pMovieData, mmckinfoSubchunk.cksize))
    {
        xr_free(m_pMovieData);
        m_pMovieData = nullptr;
        mmioClose(hmmioFile, 0);
        return false;
    }

    if (MMSYSERR_NOERROR != mmioAscend(hmmioFile, &mmckinfoSubchunk, 0))
    {
        xr_free(m_pMovieData);
        m_pMovieData = nullptr;
        mmioClose(hmmioFile, 0);
        return false;
    }

    // Найти чанк FOURCC('idx1')
    memset(&mmckinfoSubchunk, 0, sizeof(mmckinfoSubchunk));
    mmckinfoSubchunk.fccType = mmioFOURCC('i', 'd', 'x', '1');

    if (MMSYSERR_NOERROR != (res = mmioDescend(hmmioFile, &mmckinfoSubchunk, nullptr, MMIO_FINDCHUNK)) ||
        mmckinfoSubchunk.cksize <= 4 || mmckinfoSubchunk.cksize > fileSize)
    {
        xr_free(m_pMovieData);
        m_pMovieData = nullptr;
        mmioClose(hmmioFile, 0);
        return false;
    }

    // Выделить память под индекс
    m_pMovieIndex = (AVIINDEXENTRY*)xr_malloc(mmckinfoSubchunk.cksize);
    if (!m_pMovieIndex)
    {
        xr_free(m_pMovieData);
        m_pMovieData = nullptr;
        mmioClose(hmmioFile, 0);
        return false;
    }

    if (mmckinfoSubchunk.cksize != (DWORD)mmioRead(hmmioFile, (HPSTR)m_pMovieIndex, mmckinfoSubchunk.cksize))
    {
        xr_free(m_pMovieIndex);
        m_pMovieIndex = nullptr;
        xr_free(m_pMovieData);
        m_pMovieData = nullptr;
        mmioClose(hmmioFile, 0);
        return false;
    }

    // Закрыть AVI файл через mmioClose( )
    mmioClose(hmmioFile, 0);

    // The film ends before the first frame the index does not have or whose data the file does not.
    const u32 listed = std::min<u32>(m_dwFrameTotal, mmckinfoSubchunk.cksize / sizeof(AVIINDEXENTRY));
    m_dwFrameTotal = 0;
    while (m_dwFrameTotal < listed &&
        u64(m_pMovieIndex[m_dwFrameTotal].dwChunkOffset) + 8 + m_pMovieIndex[m_dwFrameTotal].dwChunkLength <= dataSize)
        ++m_dwFrameTotal;
    if (!m_dwFrameTotal)
        return false;

    if (alpha && (m_dwWidth != alpha->m_dwWidth || m_dwHeight != alpha->m_dwHeight))
    {
        Msg("! [media] %s: its alpha is not of its size, it is played without it", fname);
        xr_delete(alpha);
    }

    //-----------------------------------------------------------------
    return true;
}

// A frame without data and one the decoder refuses leave the picture as it is.
bool CAviPlayerCustom::Decompress(u32 frame, u32 flags)
{
    const AVIINDEXENTRY& entry = m_pMovieIndex[frame];
    if (!(entry.dwFlags & AVIIF_KEYFRAME))
        flags |= ICDECOMPRESS_NOTKEYFRAME;
    if (!entry.dwChunkLength)
        flags |= ICDECOMPRESS_NULLFRAME;
    m_inFormat.header.biSizeImage = entry.dwChunkLength;
    return ICDecompress(m_aviIC, flags, &m_inFormat.header, m_pMovieData + entry.dwChunkOffset + 8, &m_biOutFormat,
        m_pDecompressedBuf) == ICERR_OK;
}

bool CAviPlayerCustom::DecompressFrame(u32 dwFrameNum)
{
    if (!Decompress(dwFrameNum, 0))
        return false;

    if (alpha)
    {
        // update
        u8* alpha_buf;
        alpha->GetFrame(&alpha_buf);
        u32* dst = (u32*)m_pDecompressedBuf;
        u32* src = (u32*)alpha_buf;
        u32* end = dst + u32(m_dwWidth * m_dwHeight);
        for (; dst != end; src++, dst++)
        {
            u32& d = *dst;
            u32 s = *src;
            u32 a = (color_get_R(s) + color_get_G(s) + color_get_B(s)) / 3;
            d = subst_alpha(d, a);
        }
    }

    return true;
}

/*
GetFrame

возвращает true если кадр изменился, иначе false
*/
bool CAviPlayerCustom::GetFrame(u8** pDest)
{
    R_ASSERT(pDest);

    u32 dwCurrFrame;
    dwCurrFrame = CalcFrame();

    // Если заданный кадр равен предидущему
    if (dwCurrFrame == m_dwFrameCurrent)
    {
        *pDest = m_pDecompressedBuf;

        return false;
    }
    else
        // Если заданный кадр это Предидущий кадр + 1
        if (dwCurrFrame == m_dwFrameCurrent + 1)
    {
        ++m_dwFrameCurrent; // dwCurrFrame == m_dwFrameCurrent + 1

        *pDest = m_pDecompressedBuf;

        DecompressFrame(m_dwFrameCurrent);
        return true;
    }
    else
    {
        // Это произвольный кадр

        if (!(m_pMovieIndex[dwCurrFrame].dwFlags & AVIIF_KEYFRAME))
        {
            // Это НЕ ключевой кадр -
            // делаем PreRoll от ближайшего предидущего ключевого кадра до Заданного-1
            PreRoll(dwCurrFrame);
        }

        m_dwFrameCurrent = dwCurrFrame;

        *pDest = m_pDecompressedBuf;

        // Декомпрессим заданный кадр
        DecompressFrame(m_dwFrameCurrent);
        return true;
    }
}

// минимум проверок на валидность переданного для преролла кадра - нужна скорость
void CAviPlayerCustom::PreRoll(u32 dwFrameNum)
{
    // From the key frame before it, or from the frame after the one that is in the picture.
    u32 first = dwFrameNum ? dwFrameNum - 1 : 0;
    while (first > 0 && !(m_pMovieIndex[first].dwFlags & AVIIF_KEYFRAME) && m_dwFrameCurrent != first)
        --first;
    if (first > 0 && m_dwFrameCurrent == first && !(m_pMovieIndex[first].dwFlags & AVIIF_KEYFRAME))
        ++first;

    for (u32 frame = first; frame < dwFrameNum; ++frame)
        Decompress(frame, ICDECOMPRESS_PREROLL | ICDECOMPRESS_HURRYUP);
}

void CAviPlayerCustom::GetSize(u32* dwWidth, u32* dwHeight)
{
    if (dwWidth)
        *dwWidth = m_dwWidth;
    if (dwHeight)
        *dwHeight = m_dwHeight;
}

int CAviPlayerCustom::SetSpeed(int nPercent)
{
    int res = int(m_fCurrentRate / m_fRate * 100);

    m_fCurrentRate = m_fRate * float(nPercent / 100.0f);

    return res;
}
u32 CAviPlayerCustom::CalcFrame()
{
    if (0 == m_dwFirstFrameOffset)
        m_dwFirstFrameOffset = Device.dwTimeContinual - 1;

    return u32(floor((Device.dwTimeContinual - m_dwFirstFrameOffset) * m_fCurrentRate / 1000.0f)) % m_dwFrameTotal;
}

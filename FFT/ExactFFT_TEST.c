/*----------------------------------------------------------------------+
 |  filename:   ExactFFT_TEST.c                                         |
 |----------------------------------------------------------------------|
 |  version:    7.10                                                    |
 |  revision:   07/09/2014  11:41                                       |
 |  author:     Дробанов Артём Федорович (R1QAE)                        |
 |  e-mail:     draf@mail.ru                                            |
 |  purpose:    Тест комплексного FFT + бенчмарк                       |
 +----------------------------------------------------------------------*/

#include <time.h>
#include "ExactFFT.c"

extern FILE * GetStreamPointer(char *dirName, char *fileName, bool toWrite);
void RunKaiserBenchmark(int frameWidth, double beta, int polyDiv2, int iterations);

void RunBenchmark(int frameWidth, int cosTW, int polyDiv2, int iterations)
{
    LARGE_INTEGER freq, start, end;
    double *FFT_S, *FFT_T, *MagL, *MagR, *ACH, *ArgL, *ArgR, *PhaseLR;
    double timeProcess, timeExplore;
    int i, N2;
    bool useTaperWindow, recoverAfterTaperWindow, useNorm, direction, usePolyphase;
    CFFT_Object *fftObj;
    const char* windowNames[] = {
        "NONE(Kaiser)", "RECTANGULAR_13dB", "HANN_31dB", "HAMMING_43dB",
        "MAX_ROLLOFF_3T_46dB", "BLACKMAN_58dB", "COMPROMISE_3T_64dB",
        "EXACT_BLACKMAN_68dB", "MIN_SIDELOBE_3T_71dB", "MAX_ROLLOFF_4T_60dB",
        "COMPROMISE1_4T_82dB", "COMPROMISE2_4T_93dB", "BLACKMAN_HARRIS_92dB",
        "NUTTALL_93dB", "BLACKMAN_NUTTALL_98dB", "ROSENFIELD"};
    QueryPerformanceFrequency(&freq);
    fftObj = CFFT_Constructor_Cosine(frameWidth, cosTW, polyDiv2);
    if(fftObj == NULL) { printf("  ERROR: N=%d\n", frameWidth); return; }
    N2 = fftObj->N >> 1;
    FFT_S   = (double *)calloc(fftObj->NN, sizeof(double));
    FFT_T   = (double *)calloc(fftObj->NN, sizeof(double));
    MagL    = (double *)calloc(N2, sizeof(double));
    MagR    = (double *)calloc(N2, sizeof(double));
    ACH     = (double *)calloc(N2, sizeof(double));
    ArgL    = (double *)calloc(N2, sizeof(double));
    ArgR    = (double *)calloc(N2, sizeof(double));
    PhaseLR = (double *)calloc(N2, sizeof(double));
    for(i = 0; i < fftObj->N; ++i) {
        FFT_S[(i << 1) + 0] = sin(2.0 * M_PI * 100.0 * i / fftObj->N);
        FFT_S[(i << 1) + 1] = sin(2.0 * M_PI * 100.0 * i / fftObj->N) * 0.5;
    }
    useTaperWindow = TRUE; recoverAfterTaperWindow = FALSE;
    useNorm = TRUE; direction = TRUE; usePolyphase = FALSE;
    QueryPerformanceCounter(&start);
    for(i = 0; i < iterations; ++i)
        CFFT_Process(FFT_S, 0, FFT_T, useTaperWindow,
                     recoverAfterTaperWindow, useNorm, direction,
                     usePolyphase, fftObj);
    QueryPerformanceCounter(&end);
    timeProcess = (double)(end.QuadPart - start.QuadPart) / (double)freq.QuadPart / iterations;
    QueryPerformanceCounter(&start);
    for(i = 0; i < iterations; ++i)
        CFFT_Explore(FFT_T, MagL, MagR, ACH, ArgL, ArgR, PhaseLR,
                     usePolyphase, fftObj);
    QueryPerformanceCounter(&end);
    timeExplore = (double)(end.QuadPart - start.QuadPart) / (double)freq.QuadPart / iterations;
    printf("  N=%-6d | TW=%-22s | Process: %8.3f us | Explore: %8.3f us | Total: %8.3f us\n",
           fftObj->N, windowNames[cosTW],
           timeProcess * 1e6, timeExplore * 1e6,
           (timeProcess + timeExplore) * 1e6);
    SAFE_DELETE(FFT_S); SAFE_DELETE(FFT_T);
    SAFE_DELETE(MagL); SAFE_DELETE(MagR); SAFE_DELETE(ACH);
    SAFE_DELETE(ArgL); SAFE_DELETE(ArgR); SAFE_DELETE(PhaseLR);
    CFFT_Destructor(fftObj);
}

void RunKaiserBenchmark(int frameWidth, double beta, int polyDiv2, int iterations)
{
    LARGE_INTEGER freq, start, end;
    double *FFT_S, *FFT_T, *MagL, *MagR, *ACH, *ArgL, *ArgR, *PhaseLR;
    double timeProcess, timeExplore;
    int i, N2;
    CFFT_Object *fftObj;
    QueryPerformanceFrequency(&freq);
    fftObj = CFFT_Constructor_Kaiser(frameWidth, beta, polyDiv2);
    if(fftObj == NULL) { printf("  ERROR: N=%d\n", frameWidth); return; }
    N2 = fftObj->N >> 1;
    FFT_S   = (double *)calloc(fftObj->NN, sizeof(double));
    FFT_T   = (double *)calloc(fftObj->NN, sizeof(double));
    MagL    = (double *)calloc(N2, sizeof(double));
    MagR    = (double *)calloc(N2, sizeof(double));
    ACH     = (double *)calloc(N2, sizeof(double));
    ArgL    = (double *)calloc(N2, sizeof(double));
    ArgR    = (double *)calloc(N2, sizeof(double));
    PhaseLR = (double *)calloc(N2, sizeof(double));
    for(i = 0; i < fftObj->N; ++i) {
        FFT_S[(i << 1) + 0] = sin(2.0 * M_PI * 100.0 * i / fftObj->N);
        FFT_S[(i << 1) + 1] = sin(2.0 * M_PI * 100.0 * i / fftObj->N) * 0.5;
    }
    QueryPerformanceCounter(&start);
    for(i = 0; i < iterations; ++i)
        CFFT_Process(FFT_S, 0, FFT_T, TRUE, FALSE, TRUE, TRUE, FALSE, fftObj);
    QueryPerformanceCounter(&end);
    timeProcess = (double)(end.QuadPart - start.QuadPart) / (double)freq.QuadPart / iterations;
    QueryPerformanceCounter(&start);
    for(i = 0; i < iterations; ++i)
        CFFT_Explore(FFT_T, MagL, MagR, ACH, ArgL, ArgR, PhaseLR, FALSE, fftObj);
    QueryPerformanceCounter(&end);
    timeExplore = (double)(end.QuadPart - start.QuadPart) / (double)freq.QuadPart / iterations;
    printf("  N=%-6d | TW=%-22s | Process: %8.3f us | Explore: %8.3f us | Total: %8.3f us\n",
           fftObj->N, "Kaiser(beta=28)",
           timeProcess * 1e6, timeExplore * 1e6,
           (timeProcess + timeExplore) * 1e6);
    SAFE_DELETE(FFT_S); SAFE_DELETE(FFT_T);
    SAFE_DELETE(MagL); SAFE_DELETE(MagR); SAFE_DELETE(ACH);
    SAFE_DELETE(ArgL); SAFE_DELETE(ArgR); SAFE_DELETE(PhaseLR);
    CFFT_Destructor(fftObj);
}

int main(int argc, char* argv[])
{
    int i, frameWidth, polyDiv2, N, N2, depth, cosTW;
    double beta, ACH_Difference, sampFreq, trueFreq, exactFreq, exactFreqDiff;
    short *FFT_S_short;
    double *FFT_S, *FFT_T, *MagC, *MagL, *MagR, *ACH, *ArgC, *ArgL, *ArgR, *PhaseLR;
    int FFT_S_Offset;
    bool useTaperWindow, recoverAfterTaperWindow,
         useNorm, direction, usePolyphase, simpleMode, isMirror, isComplex;
    CFFT_Object *fftObj;
    CFFT_SelfTestResult selfTestResult;
    FILE *testSignalFile;
    int benchIterations = 10000;
    int sizes[] = {256, 512, 1024, 2048, 4096, 8192, 16384, 32768};
    int numSizes = sizeof(sizes) / sizeof(sizes[0]);
    int w;

    printf("ExactFFT TEST \"C\" 7.10, (c) TESLA, 2014\n\n");

    // ***************************************************
    // * БЕНЧМАРК ПРОИЗВОДИТЕЛЬНОСТИ
    // ***************************************************
    printf("============================================\n");
    printf("  PERFORMANCE BENCHMARK (%d iterations)\n", benchIterations);
    printf("============================================\n\n");

    printf("--- Blackman-Harris 92dB window ---\n");
    for(w = 0; w < numSizes; ++w)
        RunBenchmark(sizes[w], BLACKMAN_HARRIS_92dbPS, 0, benchIterations);

    printf("\n--- Kaiser (beta=28) window ---\n");
    for(w = 0; w < numSizes; ++w)
        RunKaiserBenchmark(sizes[w], 28, 0, benchIterations);

    printf("\n--- Polyphase FFT (polyDiv2=1, N=4096) ---\n");
    RunBenchmark(4096, BLACKMAN_HARRIS_92dbPS, 1, benchIterations);

    printf("\n============================================\n\n");

    // ***************************************************
    // * КОНСТРУКТОР
    // ***************************************************
    frameWidth = 4096;
    beta       = 28;
    polyDiv2   = 1;
    cosTW      = BLACKMAN_HARRIS_92dbPS;
    fftObj = CFFT_Constructor_Cosine(frameWidth, cosTW, polyDiv2);

    // ***************************************************
    // * САМОДИАГНОСТИКА
    // ***************************************************
    ACH_Difference = 1000;
    selfTestResult = SelfTest_RND(ACH_Difference, fftObj);

    printf("Self-Test Results:\n");
    printf("  AllOK:                           %s\n", selfTestResult.AllOK ? "PASS" : "FAIL");
    printf("  MaxDiff_ACH:                     %.10e\n", selfTestResult.MaxDiff_ACH);
    printf("  MaxDiff_ALG_to_EXP_to_ALG:       %.10e\n", selfTestResult.MaxDiff_ALG_to_EXP_to_ALG);
    printf("  MaxDiff_FORWARD_BACKWARD:        %.10e\n", selfTestResult.MaxDiff_FORWARD_BACKWARD);
    printf("  MaxDiff_FORWARD_BACKWARD_AntiTW: %.10e\n", selfTestResult.MaxDiff_FORWARD_BACKWARD_AntiTW);
    printf("  MaxDiff_PhaseLR:                 %.10e\n", selfTestResult.MaxDiff_PhaseLR);
    printf("  CFFT_Process_time (avg):         %.6f sec\n", selfTestResult.CFFT_Process_time);
    printf("  CFFT_Explore_time (avg):         %.6f sec\n\n", selfTestResult.CFFT_Explore_time);

    FFT_S          = (double *)calloc((frameWidth << 1), sizeof(double));
    FFT_S_short    = (short  *)calloc((frameWidth << 1), sizeof(short));
    FFT_T          = (double *)calloc((frameWidth << 1), sizeof(double));

    N  = fftObj->N;
    N2 = N >> 1;

    MagC    = (double *)calloc(N,  sizeof(double));
    MagL    = (double *)calloc(N2, sizeof(double));
    MagR    = (double *)calloc(N2, sizeof(double));
    ACH     = (double *)calloc(N2, sizeof(double));
    ArgC    = (double *)calloc(N,  sizeof(double));
    ArgL    = (double *)calloc(N2, sizeof(double));
    ArgR    = (double *)calloc(N2, sizeof(double));
    PhaseLR = (double *)calloc(N2, sizeof(double));

    testSignalFile = GetStreamPointer(NULL,
                     "3600_Hz_STEREO_36000_SampleRate_36_deg_65536.raw",
                     FALSE);

    if(testSignalFile == NULL)
    {
        printf("\nCan't open 3600_Hz_STEREO_36000_SampleRate_36_deg_65536.raw!");
        return 1;
    }

    fread(FFT_S_short, sizeof(short), (frameWidth << 1), testSignalFile);
    for(i = 0; i < (frameWidth << 1); ++i)
    {
        FFT_S[i] = (double)FFT_S_short[i];
    }
    DumpDouble(FFT_S, (frameWidth << 1), DUMP_NAME, "FFT_S.double");

    useTaperWindow = TRUE;
    FFT_S_Offset   = 0;
    recoverAfterTaperWindow = FALSE;
    useNorm      = TRUE;
    direction    = TRUE;
    usePolyphase = FALSE;
    isMirror     = TRUE;

    CFFT_Process(FFT_S, FFT_S_Offset, FFT_T, useTaperWindow,
                 recoverAfterTaperWindow, useNorm, direction,
                 usePolyphase, fftObj);
    DumpDouble(FFT_T, (frameWidth << 1), DUMP_NAME, "FFT_T.double");

    CFFT_Explore(FFT_T, MagL, MagR, ACH, ArgL, ArgR, PhaseLR,
                 usePolyphase, fftObj);
    DumpDouble(MagL,    N2, DUMP_NAME, "MagL.double");
    DumpDouble(MagR,    N2, DUMP_NAME, "MagR.double");
    DumpDouble(PhaseLR, N2, DUMP_NAME, "PhaseLR.double");

    CFFT_ComplexExplore(FFT_T, MagC, ArgC, usePolyphase, isMirror, fftObj);
    DumpDouble(MagC,    N,  DUMP_NAME, "MagC.double");
    DumpDouble(ArgC,    N,  DUMP_NAME, "ArgC.double");

    fclose(testSignalFile);

    sampFreq = 36000;
    trueFreq = 3600;
    depth = 20;
    isComplex = FALSE;
    exactFreq = ExactFreqAuto(MagL, depth, sampFreq, isComplex, fftObj);
    exactFreqDiff = fabs(exactFreq - trueFreq);

    DumpDouble(&exactFreq,     1, DUMP_NAME, "exactFreq.double");
    DumpDouble(&trueFreq,      1, DUMP_NAME, "trueFreq.double");
    DumpDouble(&exactFreqDiff, 1, DUMP_NAME, "exactFreqDiff.double");

    // ***************************************************
    // * ДЕСТРУКТОР
    // ***************************************************
    SAFE_DELETE(FFT_S);
    SAFE_DELETE(FFT_S_short);
    SAFE_DELETE(FFT_T);
    SAFE_DELETE(MagC);
    SAFE_DELETE(MagL);
    SAFE_DELETE(MagR);
    SAFE_DELETE(ACH);
    SAFE_DELETE(ArgC);
    SAFE_DELETE(ArgL);
    SAFE_DELETE(ArgR);
    SAFE_DELETE(PhaseLR);

    CFFT_Destructor(fftObj);

    return 0;
}
/*
 * Host Utility: Render a complete ITU-T / Bell Dial & Handshake Sequence to a 24 kHz WAV file
 *
 * Usage:
 *   ./render_handshake_wav [output.wav] [v34|v32bis|v22bis|bell212a|v21|bell103] [dial_target]
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include "modem_dsp.h"

static int ascii_strcasecmp(const char *a, const char *b)
{
    while (*a || *b) {
        int ca = toupper((unsigned char)*a++);
        int cb = toupper((unsigned char)*b++);
        if (ca != cb) {
            return ca - cb;
        }
    }
    return 0;
}

static void write_wav_header(FILE *fp, uint32_t sample_rate, uint32_t num_samples)
{
    uint32_t data_bytes = num_samples * sizeof(int16_t);
    uint32_t riff_size  = 36 + data_bytes;
    uint32_t byte_rate  = sample_rate * sizeof(int16_t);
    uint16_t block_align = sizeof(int16_t);
    uint16_t bits_per_sample = 16;
    uint16_t audio_format = 1; /* PCM */
    uint16_t num_channels = 1; /* Mono */
    uint32_t fmt_chunk_size = 16;

    fwrite("RIFF", 1, 4, fp);
    fwrite(&riff_size, 4, 1, fp);
    fwrite("WAVE", 1, 4, fp);
    fwrite("fmt ", 1, 4, fp);
    fwrite(&fmt_chunk_size, 4, 1, fp);
    fwrite(&audio_format, 2, 1, fp);
    fwrite(&num_channels, 2, 1, fp);
    fwrite(&sample_rate, 4, 1, fp);
    fwrite(&byte_rate, 4, 1, fp);
    fwrite(&block_align, 2, 1, fp);
    fwrite(&bits_per_sample, 2, 1, fp);
    fwrite("data", 1, 4, fp);
    fwrite(&data_bytes, 4, 1, fp);
}

static modem_modulation_t parse_mod(const char *name)
{
    if (!name) return MODEM_MOD_V34_33600;
    if (ascii_strcasecmp(name, "bell103") == 0)  return MODEM_MOD_BELL103;
    if (ascii_strcasecmp(name, "v21") == 0)      return MODEM_MOD_V21;
    if (ascii_strcasecmp(name, "bell212a") == 0) return MODEM_MOD_BELL212A;
    if (ascii_strcasecmp(name, "v22bis") == 0)   return MODEM_MOD_V22BIS;
    if (ascii_strcasecmp(name, "v32bis") == 0)   return MODEM_MOD_V32BIS_14400;
    return MODEM_MOD_V34_33600;
}

static void render_phase(modem_dsp_t *dsp, FILE *fp, uint32_t *total_samples, uint32_t max_samples)
{
    int16_t buf[256];
    uint32_t elapsed = 0;
    while (!modem_dsp_is_sequence_done(dsp) && elapsed < max_samples) {
        modem_dsp_render(dsp, buf, 256);
        fwrite(buf, sizeof(int16_t), 256, fp);
        elapsed += 256;
        *total_samples += 256;
    }
}

int main(int argc, char **argv)
{
    const char *out_path = (argc > 1) ? argv[1] : "handshake_v34.wav";
    modem_modulation_t mod = parse_mod((argc > 2) ? argv[2] : "v34");
    const char *target = (argc > 3) ? argv[3] : "bbs.fozztexx.com:23";

    FILE *fp = fopen(out_path, "wb");
    if (!fp) {
        perror("fopen");
        return 1;
    }

    uint32_t total_samples = 0;
    write_wav_header(fp, MODEM_DSP_SAMPLE_RATE, 0);

    modem_dsp_t dsp;
    modem_dsp_init(&dsp);

    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.modulation   = mod;
    cmd.volume       = 3;
    cmd.speaker_mode = 1;
    cmd.dtmf_ms      = 70;

    /* 1. Off-hook relay click */
    cmd.type = AUDIO_CMD_OFF_HOOK_CLICK;
    modem_dsp_apply_command(&dsp, &cmd);
    render_phase(&dsp, fp, &total_samples, MODEM_DSP_SAMPLE_RATE);

    /* 2. 350 ms of North American Dial Tone (350 + 440 Hz) */
    cmd.type = AUDIO_CMD_DIAL_TONE;
    modem_dsp_apply_command(&dsp, &cmd);
    int16_t buf[256];
    for (int i = 0; i < (MODEM_DSP_SAMPLE_RATE * 350 / 1000) / 256; i++) {
        modem_dsp_render(&dsp, buf, 256);
        fwrite(buf, sizeof(int16_t), 256, fp);
        total_samples += 256;
    }

    /* 3. DTMF Dialing of target */
    cmd.type = AUDIO_CMD_DIAL_DTMF;
    modem_dsp_dial_str_to_digits(target, cmd.digits, sizeof(cmd.digits));
    modem_dsp_apply_command(&dsp, &cmd);
    render_phase(&dsp, fp, &total_samples, MODEM_DSP_SAMPLE_RATE * 10);

    /* 4. Central office ringback cycle (440 + 480 Hz) */
    cmd.type = AUDIO_CMD_RINGBACK;
    modem_dsp_apply_command(&dsp, &cmd);
    render_phase(&dsp, fp, &total_samples, MODEM_DSP_SAMPLE_RATE * 4);

    /* 5. Full ITU-T / Bell Handshake & Equalizer Training */
    cmd.type = AUDIO_CMD_HANDSHAKE;
    modem_dsp_apply_command(&dsp, &cmd);
    render_phase(&dsp, fp, &total_samples, MODEM_DSP_SAMPLE_RATE * 10);

    /* Rewrite WAV header with final sample count */
    fseek(fp, 0, SEEK_SET);
    write_wav_header(fp, MODEM_DSP_SAMPLE_RATE, total_samples);
    fclose(fp);

    printf("Rendered %.2f seconds (%u samples @ 24 kHz) to %s\n",
           (double)total_samples / MODEM_DSP_SAMPLE_RATE,
           (unsigned)total_samples,
           out_path);
    return 0;
}

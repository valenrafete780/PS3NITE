#ifndef AUDIO_H
#define AUDIO_H
enum { SND_SHOT = 0, SND_PIRATE = 1 };
void audio_init(const char *root);
void audio_sfx(int id, float vol);
void audio_sfx_stop(int id);
float audio_sfx_time(int id);        /* segundos reproducidos (o <0 si no suena) */
void audio_music(int song);          /* -1 = silencio, 0 = song, 1 = song2 */
#endif

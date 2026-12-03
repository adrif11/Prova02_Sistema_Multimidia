/*
 * transmissor_video.c - Transmissor de vídeo (MPEG-TS/H.264 sobre UDP) com exibição local.
 *
 * Mesma pipeline do servidor.c, com um tee para mostrar localmente o que está sendo transmitido:
 *
 *                                                ┌─> queue -> videoconvert -> autovideosink                       (exibição local)
 *   videotestsrc -> capsfilter -> videoconvert -> tee
 *                                                └─> queue -> x264enc -> h264parse -> mpegtsmux -> udpsink        (transmissão)
 *
 *   videotestsrc : uma única fonte (bola animada), gerada em tempo real (is-live)
 *   capsfilter   : resolução e quadros por segundo escolhidos (parâmetros de qualidade)
 *   tee          : copia o mesmo fluxo para os dois ramos
 *   queue        : cada ramo do tee tem sua própria thread (sem ela, um ramo trava o outro)
 *   x264enc      : tune=zerolatency, speed-preset=ultrafast, bitrate (parâmetro de qualidade) e
 *                  key-int-max (= FPS: um quadro completo por segundo)
 *   h264parse: config-interval=-1     mpegtsmux: alignment=7     udpsink: host, port e sync=false
 *
 * Uso: transmissor_video [host] [porta] [largura] [altura] [fps] [bitrate_kbps]
 *      (padrão: 127.0.0.1 5000 640 360 25 500)
 */
#include <gst/gst.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
  gst_init(&argc, &argv);

  const gchar *host = argc > 1 ? argv[1] : "127.0.0.1";
  int porta = argc > 2 ? atoi(argv[2]) : 5000;
  int largura = argc > 3 ? atoi(argv[3]) : 640;
  int altura = argc > 4 ? atoi(argv[4]) : 360;
  int fps = argc > 5 ? atoi(argv[5]) : 25;
  int bitrate = argc > 6 ? atoi(argv[6]) : 500; /* kbps */
  if (porta <= 0 || largura <= 0 || altura <= 0 || fps <= 0 || bitrate <= 0) {
    g_printerr("Erro: valores invalidos.\n");
    g_printerr("Uso: transmissor_video [host] [porta] [largura] [altura] [fps] [bitrate_kbps]\n");
    return 1;
  }

  /* 1. Cria os elementos */
  GstElement *pipeline = gst_pipeline_new("transmissor");
  GstElement *fonte = gst_element_factory_make("videotestsrc", "fonte");
  GstElement *filtro = gst_element_factory_make("capsfilter", "filtro");
  GstElement *conv = gst_element_factory_make("videoconvert", "conv");
  GstElement *tee = gst_element_factory_make("tee", "tee");
  /* ramo 1: exibição local */
  GstElement *fila_tela = gst_element_factory_make("queue", "fila_tela");
  GstElement *conv_tela = gst_element_factory_make("videoconvert", "conv_tela");
  GstElement *tela = gst_element_factory_make("autovideosink", "tela");
  /* ramo 2: transmissão */
  GstElement *fila_rede = gst_element_factory_make("queue", "fila_rede");
  GstElement *enc = gst_element_factory_make("x264enc", "enc");
  GstElement *parse = gst_element_factory_make("h264parse", "parse");
  GstElement *mux = gst_element_factory_make("mpegtsmux", "mux");
  GstElement *udp = gst_element_factory_make("udpsink", "udp");

  if (!pipeline || !fonte || !filtro || !conv || !tee || !fila_tela || !conv_tela || !tela ||
      !fila_rede || !enc || !parse || !mux || !udp) {
    g_printerr("Erro: nao foi possivel criar os elementos (plugins do GStreamer instalados?).\n");
    return 1;
  }

  /* 2. Configura os parâmetros (os mesmos do servidor.c) */
  g_object_set(fonte, "is-live", TRUE, NULL);
  gst_util_set_object_arg(G_OBJECT(fonte), "pattern", "ball");
  GstCaps *caps = gst_caps_new_simple("video/x-raw", "width", G_TYPE_INT, largura, "height", G_TYPE_INT, altura,
                                      "framerate", GST_TYPE_FRACTION, fps, 1, NULL);
  g_object_set(filtro, "caps", caps, NULL);
  gst_caps_unref(caps);
  g_object_set(enc, "bitrate", bitrate, "key-int-max", fps, NULL);
  gst_util_set_object_arg(G_OBJECT(enc), "tune", "zerolatency");
  gst_util_set_object_arg(G_OBJECT(enc), "speed-preset", "ultrafast");
  g_object_set(parse, "config-interval", -1, NULL);
  g_object_set(mux, "alignment", 7, NULL);
  g_object_set(udp, "host", host, "port", porta, "sync", FALSE, NULL);

  /* 3. Adiciona à pipeline e liga os elementos.
   *    Ligar o tee a um elemento pede automaticamente um pad novo (src_0, src_1) para cada ramo. */
  gst_bin_add_many(GST_BIN(pipeline), fonte, filtro, conv, tee, fila_tela, conv_tela, tela, fila_rede, enc,
                   parse, mux, udp, NULL);
  if (!gst_element_link_many(fonte, filtro, conv, tee, NULL) ||
      !gst_element_link_many(tee, fila_tela, conv_tela, tela, NULL) ||
      !gst_element_link_many(tee, fila_rede, enc, parse, mux, udp, NULL)) {
    g_printerr("Erro: nao foi possivel ligar os elementos da pipeline.\n");
    gst_object_unref(pipeline);
    return 1;
  }

  /* 4. Executa e espera um erro (Ctrl+C encerra o programa) */
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_print("Transmitindo para %s:%d | %dx%d, %d fps, %d kbps (Ctrl+C para sair)\n", host, porta, largura, altura,
          fps, bitrate);

  GstBus *bus = gst_element_get_bus(pipeline);
  GstMessage *msg = gst_bus_timed_pop_filtered(bus, GST_CLOCK_TIME_NONE, GST_MESSAGE_ERROR | GST_MESSAGE_EOS);

  int codigo = 0;
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *erro;
    gchar *detalhes;
    gst_message_parse_error(msg, &erro, &detalhes);
    g_printerr("Erro: %s\n%s\n", erro->message, detalhes);
    g_error_free(erro);
    g_free(detalhes);
    codigo = 1;
  }

  gst_message_unref(msg);
  gst_object_unref(bus);
  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_object_unref(pipeline);
  return codigo;
}

/*
 * receptor_video.c - Receptor de vídeo (MPEG-TS/H.264 sobre UDP) que exibe e grava a transmissão.
 *
 * Mesma pipeline do cliente.c, com um tee para gravar um registro em arquivo:
 *
 *                                       ┌─> queue -> avdec_h264 -> videoconvert -> autovideosink     (exibição)
 *   udpsrc -> tsdemux -> h264parse -> tee
 *                                       └─> queue -> matroskamux -> filesink                         (registro)
 *
 *   udpsrc     : port, caps video/mpegts e reuse=FALSE (porta ocupada vira erro)
 *   tsdemux    : seus pads só aparecem quando o fluxo é analisado, então a ligação com o h264parse é feita
 *                no sinal "pad-added"
 *   tee        : copia o H.264 para os dois ramos; a gravação não recodifica (guarda o vídeo como chegou)
 *   matroskamux: empacota o H.264 em um arquivo .mkv     filesink: grava no disco (location)
 *
 * Encerramento adequado (Ctrl+C): o programa não para na hora. Ele envia EOS (fim do fluxo) à pipeline e
 * espera a mensagem EOS no bus: assim o matroskamux escreve o final do arquivo (duração e índice) antes
 * de a pipeline ir para NULL e os recursos serem liberados.
 *
 * Uso: receptor_video [porta] [arquivo]     (padrão: 5000 gravacao.mkv)
 */
#include <gst/gst.h>
#include <signal.h>
#include <stdlib.h>

static volatile sig_atomic_t pediu_para_sair = 0;

/* Ctrl+C: só marca o pedido; quem envia o EOS é o laço do main. */
static void ao_apertar_ctrl_c(int sinal) {
  pediu_para_sair = 1;
}

/* O tsdemux cria o pad de vídeo depois de analisar o fluxo; aqui ele é ligado ao h264parse. */
static void ao_criar_pad(GstElement *demux, GstPad *pad, gpointer parse) {
  GstPad *sink = gst_element_get_static_pad(GST_ELEMENT(parse), "sink");
  if (!gst_pad_is_linked(sink))
    gst_pad_link(pad, sink);
  gst_object_unref(sink);
}

int main(int argc, char *argv[]) {
  gst_init(&argc, &argv);

  int porta = argc > 1 ? atoi(argv[1]) : 5000;
  const gchar *arquivo = argc > 2 ? argv[2] : "gravacao.mkv";
  if (porta <= 0) {
    g_printerr("Erro: porta invalida.\nUso: receptor_video [porta] [arquivo]\n");
    return 1;
  }

  /* 1. Cria os elementos */
  GstElement *pipeline = gst_pipeline_new("receptor");
  GstElement *udp = gst_element_factory_make("udpsrc", "udp");
  GstElement *demux = gst_element_factory_make("tsdemux", "demux");
  GstElement *parse = gst_element_factory_make("h264parse", "parse");
  GstElement *tee = gst_element_factory_make("tee", "tee");
  /* ramo 1: exibição */
  GstElement *fila_tela = gst_element_factory_make("queue", "fila_tela");
  GstElement *dec = gst_element_factory_make("avdec_h264", "dec");
  GstElement *conv = gst_element_factory_make("videoconvert", "conv");
  GstElement *tela = gst_element_factory_make("autovideosink", "tela");
  /* ramo 2: gravação */
  GstElement *fila_arquivo = gst_element_factory_make("queue", "fila_arquivo");
  GstElement *mux = gst_element_factory_make("matroskamux", "mux");
  GstElement *disco = gst_element_factory_make("filesink", "disco");

  if (!pipeline || !udp || !demux || !parse || !tee || !fila_tela || !dec || !conv || !tela || !fila_arquivo ||
      !mux || !disco) {
    g_printerr("Erro: nao foi possivel criar os elementos (plugins do GStreamer instalados?).\n");
    return 1;
  }

  /* 2. Configura os parâmetros */
  GstCaps *caps = gst_caps_from_string("video/mpegts,systemstream=true");
  g_object_set(udp, "port", porta, "caps", caps, "reuse", FALSE, NULL);
  gst_caps_unref(caps);
  g_object_set(disco, "location", arquivo, NULL);

  /* 3. Adiciona à pipeline e liga os elementos (o tsdemux é ligado depois, no "pad-added") */
  gst_bin_add_many(GST_BIN(pipeline), udp, demux, parse, tee, fila_tela, dec, conv, tela, fila_arquivo, mux,
                   disco, NULL);
  if (!gst_element_link(udp, demux) || !gst_element_link(parse, tee) ||
      !gst_element_link_many(tee, fila_tela, dec, conv, tela, NULL) ||
      !gst_element_link_many(tee, fila_arquivo, mux, disco, NULL)) {
    g_printerr("Erro: nao foi possivel ligar os elementos da pipeline.\n");
    gst_object_unref(pipeline);
    return 1;
  }
  g_signal_connect(demux, "pad-added", G_CALLBACK(ao_criar_pad), parse);

  /* 4. Executa. A cada 100 ms confere se o Ctrl+C foi apertado; se foi, envia EOS e continua
   *    esperando até a mensagem EOS chegar (arquivo finalizado) ou passar 5 s. */
  signal(SIGINT, ao_apertar_ctrl_c);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_print("Recebendo na porta UDP %d | gravando em %s (Ctrl+C para encerrar)\n", porta, arquivo);

  GstBus *bus = gst_element_get_bus(pipeline);
  GstMessage *msg = NULL;
  int espera = 0; /* em passos de 100 ms, depois do EOS enviado */
  while (!msg) {
    msg = gst_bus_timed_pop_filtered(bus, 100 * GST_MSECOND, GST_MESSAGE_ERROR | GST_MESSAGE_EOS);
    if (!msg && pediu_para_sair) {
      if (espera == 0) {
        g_print("\nEncerrando: enviando EOS para finalizar o arquivo...\n");
        gst_element_send_event(pipeline, gst_event_new_eos());
      }
      if (++espera > 50) {
        g_printerr("O EOS nao chegou em 5 s; encerrando mesmo assim.\n");
        break;
      }
    }
  }

  int codigo = 0;
  if (msg && GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *erro;
    gchar *detalhes;
    gst_message_parse_error(msg, &erro, &detalhes);
    g_printerr("Erro: %s\n%s\n", erro->message, detalhes);
    g_error_free(erro);
    g_free(detalhes);
    codigo = 1;
  } else if (msg) {
    g_print("EOS recebido: arquivo %s finalizado.\n", arquivo);
  }

  /* 5. Libera os recursos: para a pipeline e solta as referências */
  if (msg)
    gst_message_unref(msg);
  gst_object_unref(bus);
  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_object_unref(pipeline);
  g_print("Receptor encerrado.\n");
  return codigo;
}

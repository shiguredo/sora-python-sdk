#include "sora_factory.h"

// Boost
#include <boost/dll/runtime_symbol_info.hpp>

// WebRTC
#include <api/create_peerconnection_factory.h>
#include <api/environment/environment_factory.h>
#include <api/rtc_event_log/rtc_event_log_factory.h>
#include <media/engine/webrtc_media_engine.h>
#include <rtc_base/ssl_adapter.h>

// Sora
#include <sora/audio_device_module.h>
#include <sora/sora_peer_connection_factory.h>
#include <sora/sora_video_decoder_factory.h>
#include <sora/sora_video_encoder_factory.h>

#include "dummy_audio_mixer.h"
#ifndef _WIN32
#include "dynamic_h264_decoder.h"
#include "dynamic_h264_encoder.h"
#endif

#include <stdexcept>

SoraFactory::SoraFactory(
    std::optional<std::string> openh264,
    std::optional<sora::VideoCodecPreference> video_codec_preference,
    std::optional<bool> force_i420_conversion,
    std::optional<std::string> field_trials) {
  auto env = webrtc::CreateEnvironment();
  sora::SoraClientContextConfig context_config;
  // libwebrtc のフィールドトライアルを指定する。
  // 未指定の場合は libwebrtc の既定動作になる。
  if (field_trials) {
    context_config.field_trials = *field_trials;
  }
  context_config.video_codec_factory_config.capability_config.openh264_path =
      openh264;
  if (sora::CudaContext::CanCreate()) {
    context_config.video_codec_factory_config.capability_config.cuda_context =
        sora::CudaContext::Create();
  }
  if (sora::AMFContext::CanCreate()) {
    context_config.video_codec_factory_config.capability_config.amf_context =
        sora::AMFContext::Create();
  }
  context_config.video_codec_factory_config.preference = video_codec_preference;

  if (force_i420_conversion) {
    context_config.video_codec_factory_config.encoder_factory_config
        .force_i420_conversion = *force_i420_conversion;
  }

  // Audio デバイスは使わない、 use_audio_device を true にしただけでデバイスを掴んでしまうので常に false
  context_config.use_audio_device = false;
  context_config.configure_dependencies =
      [openh264,
       &env](webrtc::PeerConnectionFactoryDependencies& dependencies) {
        // 通常の AudioMixer を使うと use_audio_device が false のとき、音声のループは全て止まってしまうので自前の AudioMixer を使う
        // libwebrtc m159 で PeerConnectionFactoryDependencies::worker_thread が削除され、
        // network thread が worker thread を兼ねるようになったため network thread で生成する
        dependencies.audio_mixer = dependencies.network_thread->BlockingCall(
            [&env]() { return DummyAudioMixer::Create(env); });
      };
  context_ = sora::SoraClientContext::Create(context_config);
  if (context_ == nullptr) {
    throw std::runtime_error(
        "Failed to create SoraClientContext. Check that OpenH264 library "
        "path is correct and codec dependencies are available");
  }
}

webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface>
SoraFactory::GetPeerConnectionFactory() const {
  return context_->peer_connection_factory();
};

webrtc::scoped_refptr<webrtc::ConnectionContext>
SoraFactory::GetConnectionContext() const {
  return context_->connection_context();
};

webrtc::NetworkManager* SoraFactory::default_network_manager() {
  return context_->signaling_thread()->BlockingCall([this]() {
    return context_->connection_context()->default_network_manager();
  });
}
webrtc::PacketSocketFactory* SoraFactory::default_socket_factory() {
  return context_->signaling_thread()->BlockingCall([this]() {
    return context_->connection_context()->default_socket_factory();
  });
}

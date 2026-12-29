// Windows desktop speech recognizer. Input is a bounded 16 kHz PCM stream, never a device.
using System;
using System.IO;
using System.Globalization;
using System.Speech.AudioFormat;
using System.Speech.Recognition;
using System.Speech.Synthesis;
using System.Text;
class Dictate {
    static int Main(string[] args) {
        try {
            var format = new SpeechAudioFormatInfo(16000, AudioBitsPerSample.Sixteen, AudioChannel.Mono);
            Console.OutputEncoding = new UTF8Encoding(false);
            using (var pcm = new MemoryStream())
            using (var engine = new SpeechRecognitionEngine(CultureInfo.GetCultureInfo("zh-CN"))) {
                if (args.Length == 1 && args[0] == "--test") {
                    using (var speaker = new SpeechSynthesizer()) {
                        speaker.SelectVoice("Microsoft Huihui Desktop");
                        speaker.SetOutputToAudioStream(pcm,format);
                        speaker.Speak("\u4f60\u597d\uff0c\u4eca\u5929\u5929\u6c14\u5f88\u597d");
                        speaker.SetOutputToNull();
                    }
                } else {
                    var input = Console.OpenStandardInput();
                    byte[] block = new byte[4096];
                    int n;
                    while ((n = input.Read(block,0,block.Length)) > 0) {
                        if (pcm.Length+n>320000) return 2;
                        pcm.Write(block,0,n);
                    }
                }
                if (pcm.Length<12800 || pcm.Length>320000 || pcm.Length%2!=0) return 2;
                pcm.Position=0;
                engine.LoadGrammar(new DictationGrammar());
                engine.SetInputToAudioStream(pcm,format);
                var text = new StringBuilder();
                using (var done = new System.Threading.ManualResetEvent(false)) {
                    bool failed=false;
                    engine.SpeechRecognized += (sender,e) => { text.Append(e.Result.Text); };
                    engine.RecognizeCompleted += (sender,e) => {
                        failed=e.Error!=null || e.Cancelled;
                        done.Set();
                    };
                    engine.RecognizeAsync(RecognizeMode.Multiple);
                    if (!done.WaitOne(7000) || failed) return 3;
                }
                Console.Write(text.ToString());
                return 0;
            }
        } catch (Exception e) {
            Console.Error.WriteLine(e.GetType().Name);
            return 1;
        }
    }
}

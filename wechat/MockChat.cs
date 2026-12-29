// Local WPF test window. Has no network, clipboard, keyboard or Weixin access.
using System;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Controls;
using System.Threading;

class MockChat : Window {
    class ChatPeer : WindowAutomationPeer {
        public ChatPeer(Window w) : base(w) {}
        protected override string GetClassNameCore() { return "mmui::ChatSingleWindow"; }
    }
    class ListPeer : FrameworkElementAutomationPeer {
        public ListPeer(StackPanel s) : base(s) {}
        protected override AutomationControlType GetAutomationControlTypeCore() { return AutomationControlType.List; }
        protected override bool IsControlElementCore() { return true; }
    }
    class Messages : StackPanel {
        protected override AutomationPeer OnCreateAutomationPeer() { return new ListPeer(this); }
    }
    class ItemPeer : TextBlockAutomationPeer {
        public ItemPeer(TextBlock i) : base(i) {}
        protected override string GetClassNameCore() { return "mmui::ChatTextItemView"; }
    }
    class Item : TextBlock {
        protected override AutomationPeer OnCreateAutomationPeer() { return new ItemPeer(this); }
    }
    protected override AutomationPeer OnCreateAutomationPeer() { return new ChatPeer(this); }
    [STAThread]
    static void Main() {
        Console.OutputEncoding = new System.Text.UTF8Encoding(false);
        var w = new MockChat {Title="Watch206Test",Left=-20000,Top=-20000,
            Width=320,Height=280,ShowInTaskbar=false,ShowActivated=false};
        var panel = new StackPanel();
        var list = new Messages();
        AutomationProperties.SetName(list,"消息");
        var row = new Item {Text="明天见"};
        AutomationProperties.SetName(row,"明天见");
        list.Children.Add(row);
        var input = new TextBox();
        AutomationProperties.SetAutomationId(input,"chat_input_field");
        var btn = new Button {Content="发送(S)"};
        btn.Click += (s,e)=>Console.WriteLine("click:" + input.Text);
        panel.Children.Add(list);
        panel.Children.Add(input);
        panel.Children.Add(btn);
        w.Content = panel;
        w.ContentRendered += (s,e)=>Console.WriteLine("ready");
        var t = new Thread(()=>{
            for (;;) {
                var line = Console.ReadLine();
                if (line == null) break;
                w.Dispatcher.Invoke(new Action(()=>{
                    input.Text = line;
                    Console.WriteLine("draft");
                }));
            }
            w.Dispatcher.Invoke(new Action(w.Close));
        });
        t.IsBackground = true;
        t.Start();
        new Application().Run(w);
    }
}

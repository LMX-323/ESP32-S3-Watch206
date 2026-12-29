// One JSON request on stdin. Never switch chats, type keys or use the clipboard.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;
using System.Windows.Automation;

class Weixin {
    public class Request {
        public string title {get;set;}
        public string window {get;set;}
        public string item {get;set;}
        public string body {get;set;}
        public string reply {get;set;}
        public bool probe {get;set;}
    }
    class Refused : Exception { public Refused(string reason) : base(reason) {} }
    static void Require(bool ok, string reason) { if (!ok) throw new Refused(reason); }
    static Condition Eq(AutomationProperty property, object value) {
        return new PropertyCondition(property,value);
    }
    static AutomationElement One(AutomationElement root, Condition filter, string error) {
        var matches = root.FindAll(TreeScope.Descendants,filter);
        Require(matches.Count == 1,error);
        return matches[0];
    }
    static string Id(AutomationElement e) { return String.Join(".", e.GetRuntimeId()); }
    static AutomationElement Chat(string title) {
#if FIXTURE
        var ids = new[]{Int32.Parse(Environment.GetEnvironmentVariable("TEST_WINDOW_PID"))};
#else
        var ids = Process.GetProcessesByName("Weixin").Select(p=>p.Id).ToArray();
#endif
        Require(ids.Length > 0,"offline");
        var windows = AutomationElement.RootElement.FindAll(TreeScope.Children,
            new AndCondition(Eq(AutomationElement.ClassNameProperty,"mmui::ChatSingleWindow"),
                             Eq(AutomationElement.NameProperty,title)));
        var matches = windows.Cast<AutomationElement>().Where(w=>ids.Contains(w.Current.ProcessId)).ToArray();
        Require(matches.Length == 1,"window");
        return matches[0];
    }
    static string WindowId(AutomationElement w) {
        int pid = w.Current.ProcessId;
        return pid + "/" + Process.GetProcessById(pid).StartTime.Ticks + "/" + w.Current.NativeWindowHandle + "/" + Id(w);
    }
    static Request Snapshot(AutomationElement w) {
        var list = One(w,new AndCondition(Eq(AutomationElement.ControlTypeProperty,ControlType.List),
            new OrCondition(new[]{"消息","Messages","訊息"}.Select(n=>Eq(AutomationElement.NameProperty,n)).ToArray())),"list");
        var last = TreeWalker.ControlViewWalker.GetLastChild(list);
        var snap = new Request {window=WindowId(w),title=w.Current.Name,item="",body=""};
        if (last != null) {
            snap.item = Id(last);
            if (last.Current.ClassName == "mmui::ChatTextItemView") snap.body = last.Current.Name;
        }
        return snap;
    }
    static void Verify(Request q, AutomationElement w) {
        var now = Snapshot(w);
        Require(q.window == now.window && q.title == now.title && q.item == now.item &&
                !String.IsNullOrWhiteSpace(q.body) && q.body == now.body,"changed");
    }
    static ValuePattern Editor(AutomationElement w) {
        var edit = One(w,new AndCondition(Eq(AutomationElement.ControlTypeProperty,ControlType.Edit),
            Eq(AutomationElement.AutomationIdProperty,"chat_input_field")),"editor");
        object pattern;
        Require(edit.TryGetCurrentPattern(ValuePattern.Pattern,out pattern) && edit.Current.IsEnabled,"editor");
        return (ValuePattern)pattern;
    }
    static AutomationElement SendButton(AutomationElement w) {
        var btn = One(w,new AndCondition(Eq(AutomationElement.ControlTypeProperty,ControlType.Button),
            new OrCondition(new[]{"发送(S)","发送","Send","Send(S)","傳送"}.Select(n=>Eq(AutomationElement.NameProperty,n)).ToArray())),"button");
        object pattern;
        Require(btn.TryGetCurrentPattern(InvokePattern.Pattern,out pattern),"button");
        return btn;
    }
    static object Run(Request q) {
        Require(!String.IsNullOrWhiteSpace(q.title),"window");
        var w = Chat(q.title);
        if (q.probe) {
            var snapshot = Snapshot(w);
            string issue = "";
            try {
                var field = Editor(w);
                SendButton(w);
                Require(!field.Current.IsReadOnly && field.Current.Value == "","draft");
            } catch (Refused e) { issue = e.Message; }
            return new {text=!String.IsNullOrWhiteSpace(snapshot.body),issue=issue};
        }
        if (q.reply == null) return Snapshot(w);
        Require(q.reply.Length <= 128 && !String.IsNullOrWhiteSpace(q.reply) &&
                !q.reply.Any(Char.IsControl),"reply");
        Verify(q,w);
        var input = Editor(w);
        var send = SendButton(w);
        Require(!input.Current.IsReadOnly && input.Current.Value == "","draft");
        Verify(q,w);
        input.SetValue(q.reply);
        // If the app changes, leave any draft untouched for manual inspection.
        Require(Editor(w).Current.Value == q.reply,"editor");
        Verify(q,Chat(q.title));
        Require(input.Current.Value == q.reply && send.Current.IsEnabled,"button");
        ((InvokePattern)send.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        return new {status="invoked"};
    }
    static void Main() {
        Console.InputEncoding = Console.OutputEncoding = new UTF8Encoding(false);
        var json = new JavaScriptSerializer();
        object result;
        try { result = Run(json.Deserialize<Request>(Console.ReadLine())); }
        catch (Refused e) { result = new {error=e.Message}; }
        catch { result = new {error="uia"}; }
        Console.WriteLine(json.Serialize(result));
    }
}

#:package Mono.Cecil@0.11.6
#:property PublishAot=false
// Patches Cloud Patrol 1.9.6's Assembly-CSharp.dll:  dotnet run patch.cs -- IN.dll OUT.dll
using Mono.Cecil;
using Mono.Cecil.Cil;

var m = ModuleDefinition.ReadModule(args[0]);
var ts = m.TypeSystem;
const string Mark = "*PORT-AL*TOY";     // portal.c's ptGet_WebCode, after the game's "-"

TypeDefinition Type(string n) => m.GetTypes().Single(t => t.FullName == n);
MethodDefinition Method(string type, string n, int count = -1) =>
    Type(type).Methods.Single(x => x.Name == n && (count < 0 || x.Parameters.Count == count));
// a method outside this assembly that the game already calls somewhere
MethodReference Used(string fullName) => m.GetMemberReferences().OfType<MethodReference>().First(x => x.FullName == fullName);
ILProcessor Rewrite(MethodDefinition d)
{
    d.Body = new MethodBody(d);
    return d.Body.GetILProcessor();
}
void Return(MethodDefinition d, bool value)
{
    var il = Rewrite(d);
    il.Emit(value ? OpCodes.Ldc_I4_1 : OpCodes.Ldc_I4_0);
    il.Emit(OpCodes.Ret);
}

// 1. The game data is inside the APK: go to the title without looking for an OBB or for external storage.
{
    var d = Method("SplashScreenController", "Start");
    var il = Rewrite(d);
    il.Emit(OpCodes.Ldc_I4, 60);
    il.Emit(OpCodes.Call, Used("System.Void UnityEngine.Application::set_targetFrameRate(System.Int32)"));
    il.Emit(OpCodes.Ldstr, "Title");
    il.Emit(OpCodes.Call, Used("System.Void UnityEngine.Application::LoadLevel(System.String)"));
    il.Emit(OpCodes.Ldc_I4_0);
    il.Emit(OpCodes.Newarr, ts.Object);
    il.Emit(OpCodes.Callvirt, new MethodReference("GetEnumerator", d.ReturnType,
        new TypeReference("System", "Array", m, ts.CoreLibrary)) { HasThis = true });
    il.Emit(OpCodes.Ret);
}

// 2. Show the portal buttons. The "import from SWAP Force" button stays hidden: its server is gone.
Return(Method("ServerVariables", "get_HidePortalButton"), false);

// 3. Nothing to sign in to: no shared Activate account, no Activate advert on the title screen.
Return(Method("Bedrock", "CheckSharedCredentials"), false);
Rewrite(Method("TitleController", "TryShowActivateAd")).Emit(OpCodes.Ret);

// 4. Linking a toy asked the server whether its code was real. The toy on the portal is the proof now;
//    a typed code can't be checked without the server, so it gets the game's own "no server" message at once.
{
    var begin = Method("ToyLinkManager", "BeginToyLink");
    var il = Rewrite(begin);
    var typed = il.Create(OpCodes.Ldarg_0);
    var end = il.Create(OpCodes.Ret);
    il.Emit(OpCodes.Ldarg_2);
    il.Emit(OpCodes.Ldstr, Mark);
    il.Emit(OpCodes.Call, Used("System.Boolean System.String::op_Equality(System.String,System.String)"));
    il.Emit(OpCodes.Brfalse, typed);
    il.Emit(OpCodes.Ldarg_1);
    il.Emit(OpCodes.Call, Method("PortalManager", "get_Instance"));
    il.Emit(OpCodes.Callvirt, Method("PortalManager", "get_DetectedToySubType"));
    il.Emit(OpCodes.Callvirt, Method("ILinkable", "UnlockFromToy"));
    il.Emit(OpCodes.Ldarg_0);
    il.Emit(OpCodes.Call, Method("ToyLinkManager", "Dismiss"));
    il.Emit(OpCodes.Ldarg_3);
    il.Emit(OpCodes.Brfalse, end);
    il.Emit(OpCodes.Ldarg_3);
    il.Emit(OpCodes.Callvirt, Used("System.Void System.Action::Invoke()"));
    il.Emit(OpCodes.Ret);
    il.Append(typed);
    il.Emit(OpCodes.Ldarg_1);
    il.Emit(OpCodes.Callvirt, Method("ILinkable", "get_ToyLinkDisplayName"));
    il.Emit(OpCodes.Call, Method("LocalizationManager", "get_Instance"));
    il.Emit(OpCodes.Ldstr, "TOYLINK_ERROR_NO_BEDROCK");
    il.Emit(OpCodes.Callvirt, Method("LocalizationManager", "GetString"));
    il.Emit(OpCodes.Call, Method("ToyLinkManager", "FailAndShowError"));
    il.Append(end);

    var can = Method("ToyLinkManager", "CanToyLink");       // only the portal asks: always yes
    il = Rewrite(can);
    end = il.Create(OpCodes.Ret);
    il.Emit(OpCodes.Ldarg_3);
    il.Emit(OpCodes.Brfalse, end);
    il.Emit(OpCodes.Ldarg_3);
    il.Emit(OpCodes.Callvirt, Used("System.Void System.Action::Invoke()"));
    il.Append(end);
}

// 5. Achievements: every change is saved (this Android build dropped what a run earned) and reported to portal.c.
{
    var lib = m.ModuleReferences.FirstOrDefault(r => r.Name == "PortalController");
    var report = new MethodDefinition("vpAchievement", MethodAttributes.Public | MethodAttributes.Static |
        MethodAttributes.PInvokeImpl | MethodAttributes.HideBySig, ts.Void)
    {
        PInvokeInfo = new PInvokeInfo(PInvokeAttributes.CallConvWinapi, "vpAchievement", lib),
        IsPreserveSig = true,
    };
    report.Parameters.Add(new ParameterDefinition("id", ParameterAttributes.None, ts.String));
    report.Parameters.Add(new ParameterDefinition("step", ParameterAttributes.None, ts.Int32));
    report.Parameters.Add(new ParameterDefinition("count", ParameterAttributes.None, ts.Int32));
    Type("LibPortal").Methods.Add(report);

    const string data = "Achievements/AchievementData";
    FieldDefinition F(string n) => Type(data).Fields.Single(f => f.Name == n);
    var save = Method(data, "SaveProgressToPersistentStorage");
    foreach (var name in new[] { "LoadProgressFromPersistentStorage", "set_step" })
    {
        var body = Method(data, name).Body;
        var il = body.GetILProcessor();
        var ret = body.Instructions[^1];
        if (ret.OpCode != OpCodes.Ret || body.Instructions.Count(i => i.OpCode == OpCodes.Ret) != 1) throw new Exception(name);
        void Add(OpCode op, object? o = null) => il.InsertBefore(ret, o switch
        {
            MethodDefinition x => il.Create(op, x),
            FieldDefinition x => il.Create(op, x),
            MethodReference x => il.Create(op, x),
            _ => il.Create(op),
        });
        if (name == "set_step")
        {
            Add(OpCodes.Ldarg_0); Add(OpCodes.Call, save);
            // an earned one goes to disk now: PlayerPrefs are otherwise only written when the game is left normally
            var after = il.Create(OpCodes.Nop);
            Add(OpCodes.Ldarg_0); Add(OpCodes.Ldfld, F("_step"));
            Add(OpCodes.Ldarg_0); Add(OpCodes.Ldfld, F("stepCount"));
            il.InsertBefore(ret, il.Create(OpCodes.Blt, after));
            Add(OpCodes.Call, Used("System.Void UnityEngine.PlayerPrefs::Save()"));
            il.InsertBefore(ret, after);
        }
        Add(OpCodes.Ldarg_0); Add(OpCodes.Ldfld, F("id"));
        Add(OpCodes.Ldarg_0); Add(OpCodes.Ldfld, F("_step"));
        Add(OpCodes.Ldarg_0); Add(OpCodes.Ldfld, F("stepCount"));
        Add(OpCodes.Call, report);
    }
}

m.Write(args[1]);

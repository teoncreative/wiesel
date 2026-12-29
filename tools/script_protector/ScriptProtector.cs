//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using Mono.Cecil;
using Mono.Cecil.Cil;

// Makes the scripts of an exported game hard to read. The exporter compiles
// and runs it, see w_script_protection.h.
public static class ScriptProtector
{
    // Commands, each returning what went wrong or nothing:
    //   protect ASSEMBLY NAMES_FILE SEARCH_DIR...
    //       gives everything in the assembly a meaningless name that is not
    //       looked up by its name and takes its texts out of plain sight.
    //       Which name became which goes into NAMES_FILE.
    //   strip ASSEMBLY
    //       removes the code of all methods, once there is machine code.
    public static string Run(string[] args)
    {
        try
        {
            if (args[0] == "protect")
            {
                new Protection(args[1], args.Skip(3)).Run(args[2]);
            }
            else if (args[0] == "strip")
            {
                CodeStripper.Strip(args[1]);
            }
            else
            {
                return "Unknown command " + args[0];
            }
            return null;
        }
        catch (Exception e)
        {
            return e.ToString();
        }
    }

    public static int Main(string[] args)
    {
        string problem = Run(args);
        Console.Error.WriteLine(problem ?? "done");
        return problem == null ? 0 : 1;
    }
}

class Protection
{
    // Put on a type or a member whose name matters, because the game looks it
    // up or shows it.
    const string KeepAttribute = "WieselEngine.KeepNameAttribute";
    // Tells the engine that the scripts cannot run without machine code.
    const string Marker = "Protected";

    readonly string path;
    readonly ModuleDefinition module;
    readonly List<TypeDefinition> types = new List<TypeDefinition>();
    readonly List<MethodDefinition> methods = new List<MethodDefinition>();
    // What it calls something by, wherever that is not the definition itself.
    readonly List<KeyValuePair<MemberReference, MemberReference>> references =
        new List<KeyValuePair<MemberReference, MemberReference>>();
    readonly HashSet<string> inherited = new HashSet<string>();
    readonly HashSet<TypeDefinition> namedEnums = new HashSet<TypeDefinition>();
    readonly SortedSet<string> notes = new SortedSet<string>();
    readonly Dictionary<string, string> newNames =
        new Dictionary<string, string>();
    readonly SortedDictionary<string, string> table =
        new SortedDictionary<string, string>(StringComparer.Ordinal);
    readonly Names names = new Names();

    public Protection(string path, IEnumerable<string> searchDirs)
    {
        this.path = path;
        var resolver = new DefaultAssemblyResolver();
        // The working folder may have assemblies of another build.
        resolver.RemoveSearchDirectory(".");
        resolver.RemoveSearchDirectory("bin");
        foreach (string dir in searchDirs)
        {
            resolver.AddSearchDirectory(dir);
        }
        module = ModuleDefinition.ReadModule(path, new ReaderParameters
        {
            AssemblyResolver = resolver,
            InMemory = true,
            ReadingMode = ReadingMode.Immediate
        });
        foreach (TypeDefinition type in module.Types)
        {
            AddType(type);
        }
    }

    void AddType(TypeDefinition type)
    {
        if (type.Name == "<Module>")
        {
            return;
        }
        types.Add(type);
        methods.AddRange(type.Methods);
        foreach (TypeDefinition nested in type.NestedTypes)
        {
            AddType(nested);
        }
    }

    public void Run(string namesFile)
    {
        CollectReferences();
        CollectInherited();
        // Before the first name changes, since names decide.
        var kept = new HashSet<IMemberDefinition>(Members().Where(IsKept));
        foreach (string name in Members().Select(m => m.Name)
                     .Concat(inherited)
                     .Append(Marker))
        {
            names.Reserve(name);
        }

        HideTexts();
        RemoveWhatOnlyReadersNeed(kept);
        Rename(kept);

        module.Types.Add(new TypeDefinition(
            "", Marker, TypeAttributes.NotPublic | TypeAttributes.Abstract,
            module.TypeSystem.Object));
        module.Mvid = Guid.NewGuid();
        module.Write(path);
        WriteNames(namesFile);
    }

    IEnumerable<IMemberDefinition> Members()
    {
        return types.Cast<IMemberDefinition>()
            .Concat(types.SelectMany(type => type.Fields))
            .Concat(methods);
    }

    // --- What has to keep its name ---

    static bool Has(ICustomAttributeProvider member, string attribute)
    {
        return member.CustomAttributes.Any(
            a => a.AttributeType.FullName == attribute);
    }

    static bool DerivesFrom(TypeDefinition type, string name)
    {
        TypeReference parent = type.BaseType;
        while (parent != null)
        {
            if (parent.FullName == name)
            {
                return true;
            }
            parent = Resolve(parent).BaseType;
        }
        return false;
    }

    static bool IsBehavior(TypeDefinition type)
    {
        return DerivesFrom(type, "WieselEngine.MonoBehavior");
    }

    static bool IsKeptWithMembers(TypeDefinition type)
    {
        // Values given to an attribute name its members.
        return Has(type, KeepAttribute) ||
               DerivesFrom(type, "System.Attribute");
    }

    bool IsKept(IMemberDefinition member)
    {
        TypeDefinition owner = member.DeclaringType;
        if (Has(member, KeepAttribute) ||
            (owner != null && IsKeptWithMembers(owner)))
        {
            return true;
        }
        if (member is TypeDefinition type)
        {
            // Scenes and prefabs name the behaviors they use.
            return IsKeptWithMembers(type) || IsBehavior(type);
        }
        if (member is FieldDefinition field)
        {
            if (field.IsRuntimeSpecialName)
            {
                return true;
            }
            if (owner.IsEnum)
            {
                return namedEnums.Contains(owner);
            }
            // The editor saves public ones, network variables are found by name.
            return IsBehavior(owner) && field.IsPublic && !field.IsLiteral;
        }
        var method = (MethodDefinition)member;
        if (method.IsRuntimeSpecialName || method.IsRuntime ||
            method.IsInternalCall)
        {
            return true;
        }
        if (method.IsVirtual && !method.HasOverrides &&
            inherited.Contains(method.Name))
        {
            return true;
        }
        return IsBehavior(owner) &&
               (method.Name.StartsWith("On", StringComparison.Ordinal) ||
                Has(method, "WieselEngine.ServerRpcAttribute") ||
                Has(method, "WieselEngine.ClientRpcAttribute"));
    }

    // The names of all methods that something outside of the scripts declares
    // and a type in them may override or implement.
    void CollectInherited()
    {
        var seen = new HashSet<string>();
        foreach (TypeDefinition type in types)
        {
            AddInherited(type, seen);
        }
    }

    void AddInherited(TypeDefinition type, HashSet<string> seen)
    {
        if (!seen.Add(type.FullName))
        {
            return;
        }
        if (type.Module != module)
        {
            inherited.UnionWith(type.Methods.Where(m => m.IsVirtual)
                                    .Select(m => m.Name));
        }
        if (type.BaseType != null)
        {
            AddInherited(Resolve(type.BaseType), seen);
        }
        foreach (InterfaceImplementation implementation in type.Interfaces)
        {
            AddInherited(Resolve(implementation.InterfaceType), seen);
        }
    }

    static TypeDefinition Resolve(TypeReference type)
    {
        TypeDefinition definition = type.Resolve();
        if (definition == null)
        {
            throw new Exception("The type " + type.FullName + " is not found");
        }
        return definition;
    }

    // --- References ---

    void CollectReferences()
    {
        foreach (MethodDefinition method in methods)
        {
            foreach (MethodReference overridden in method.Overrides)
            {
                AddReference(overridden);
            }
            if (!method.HasBody)
            {
                continue;
            }
            foreach (Instruction instruction in method.Body.Instructions)
            {
                if (instruction.Operand is MemberReference member)
                {
                    AddReference(member);
                    CheckLookups(method, instruction, member);
                }
            }
        }
    }

    void AddReference(MemberReference member)
    {
        if (member is GenericInstanceMethod instance)
        {
            member = instance.ElementMethod;
        }
        // Types of the module are always referred to by their definition.
        if (member is TypeReference || member is IMemberDefinition ||
            member.DeclaringType.GetElementType().Module != module ||
            !(member.DeclaringType.GetElementType() is TypeDefinition))
        {
            return;
        }
        var definition = member is MethodReference method
            ? (MemberReference)method.Resolve()
            : ((FieldReference)member).Resolve();
        if (definition == null)
        {
            // The methods an array type brings along
            if (member.DeclaringType.IsArray)
            {
                return;
            }
            throw new Exception(member.FullName + " is not found");
        }
        references.Add(new KeyValuePair<MemberReference, MemberReference>(
            member, definition));
    }

    // Finds what is looked up or shown by its name while the game runs.
    void CheckLookups(MethodDefinition method, Instruction instruction,
                      MemberReference member)
    {
        string where = method.DeclaringType.FullName + "." + method.Name;
        TypeDefinition boxed = member is TypeReference type
            ? type.GetElementType() as TypeDefinition
            : null;
        if (boxed != null && boxed.IsEnum)
        {
            if (instruction.OpCode == OpCodes.Constrained &&
                instruction.Next.Operand is MethodReference called &&
                called.Name == "ToString")
            {
                namedEnums.Add(boxed);
            }
            else if (instruction.OpCode == OpCodes.Box &&
                     !IsKeptWithMembers(boxed))
            {
                notes.Add("If it becomes text in " + where + ", the members " +
                          "of " + boxed.FullName + " have meaningless names");
            }
            return;
        }
        if (!(member is MethodReference call))
        {
            return;
        }
        string owner = call.DeclaringType.FullName;
        if (owner == "System.Enum" &&
            (call.Name.Contains("Name") || call.Name.Contains("Parse") ||
             call.Name == "Format"))
        {
            // Which enum it is about is a type in the same method.
            foreach (Instruction other in method.Body.Instructions)
            {
                if (other.Operand is TypeDefinition named && named.IsEnum)
                {
                    namedEnums.Add(named);
                }
            }
            if (call is GenericInstanceMethod generic &&
                generic.GenericArguments[0] is TypeDefinition argument)
            {
                namedEnums.Add(argument);
            }
        }
        else if ((owner == "System.Type" &&
                  (call.Name.StartsWith("Get", StringComparison.Ordinal) ||
                   call.Name == "get_FullName") &&
                  call.Name != "GetTypeFromHandle") ||
                 (owner == "System.Reflection.MemberInfo" &&
                  call.Name == "get_Name") ||
                 owner == "System.Activator")
        {
            notes.Add(where + " uses " + owner + "." + call.Name +
                      ", which finds or gives the new names");
        }
    }

    // --- Texts ---

    void HideTexts()
    {
        var texts = new HiddenTexts(module);
        foreach (MethodDefinition method in methods)
        {
            if (method.HasBody)
            {
                texts.Hide(method.Body);
            }
        }
        TypeDefinition holder = texts.Finish();
        if (holder != null)
        {
            // Named like everything else.
            AddType(holder);
        }
    }

    // --- Leftovers of the source ---

    void RemoveWhatOnlyReadersNeed(HashSet<IMemberDefinition> kept)
    {
        Collection(module.Assembly.CustomAttributes, a =>
            a.AttributeType.Namespace == "System.Reflection" ||
            a.AttributeType.Namespace == "System.Diagnostics" ||
            a.AttributeType.Name == "TargetFrameworkAttribute");
        Collection(module.CustomAttributes, IsForCompilers);
        foreach (TypeDefinition type in types)
        {
            Collection(type.CustomAttributes, IsForCompilers);
            foreach (GenericParameter parameter in type.GenericParameters)
            {
                Collection(parameter.CustomAttributes, IsForCompilers);
                parameter.Name = "T";
            }
            foreach (FieldDefinition field in type.Fields)
            {
                Collection(field.CustomAttributes, IsForCompilers);
            }
            if (IsKeptWithMembers(type))
            {
                continue;
            }
            type.Events.Clear();
            type.Properties.Clear();
            if (!type.IsEnum)
            {
                // Constants have long been put where they are used.
                Collection(type.Fields, f => f.IsLiteral && !kept.Contains(f));
            }
        }
        foreach (MethodDefinition method in methods)
        {
            Collection(method.CustomAttributes, IsForCompilers);
            Collection(method.MethodReturnType.CustomAttributes,
                       IsForCompilers);
            foreach (GenericParameter parameter in method.GenericParameters)
            {
                Collection(parameter.CustomAttributes, IsForCompilers);
                parameter.Name = "T";
            }
            foreach (ParameterDefinition parameter in method.Parameters)
            {
                Collection(parameter.CustomAttributes, IsForCompilers);
            }
            if (IsKeptWithMembers(method.DeclaringType))
            {
                continue;
            }
            method.SemanticsAttributes = MethodSemanticsAttributes.None;
            foreach (ParameterDefinition parameter in method.Parameters)
            {
                parameter.Name = "";
                parameter.HasDefault = false;
                parameter.IsOptional = false;
                parameter.Constant = null;
                parameter.HasConstant = false;
            }
        }
    }

    static bool IsForCompilers(CustomAttribute attribute)
    {
        TypeReference type = attribute.AttributeType;
        return type.Namespace == "System.Runtime.CompilerServices" ||
               type.Namespace == "System.Diagnostics" ||
               type.Namespace == "Microsoft.CodeAnalysis" ||
               type.FullName == "System.ObsoleteAttribute" ||
               type.FullName == "System.ParamArrayAttribute";
    }

    static void Collection<T>(ICollection<T> items, Func<T, bool> remove)
    {
        foreach (T item in items.Where(remove).ToList())
        {
            items.Remove(item);
        }
    }

    // --- Names ---

    void Rename(HashSet<IMemberDefinition> kept)
    {
        // By the name as they were, for the table.
        var renamed = new List<KeyValuePair<IMemberDefinition, string>>();
        foreach (IMemberDefinition member in Members())
        {
            if (kept.Contains(member) ||
                (member is MethodDefinition method &&
                 method.IsRuntimeSpecialName))
            {
                continue;
            }
            // One name for all members that were called alike, so overrides
            // and implementations stay what they are. Types share no names,
            // there may be more than one in different places.
            string name;
            if (member is TypeDefinition)
            {
                name = names.Next();
            }
            else if (!newNames.TryGetValue(member.Name, out name))
            {
                name = names.Next();
                newNames.Add(member.Name, name);
            }
            table[name] = member is TypeDefinition ? member.FullName
                                                   : member.Name;
            renamed.Add(
                new KeyValuePair<IMemberDefinition, string>(member, name));
        }
        foreach (KeyValuePair<IMemberDefinition, string> pair in renamed)
        {
            pair.Key.Name = pair.Value;
            if (pair.Key is TypeDefinition type)
            {
                type.Namespace = "";
            }
        }
        foreach (KeyValuePair<MemberReference, MemberReference> pair in
                 references)
        {
            pair.Key.Name = pair.Value.Name;
        }
    }

    void WriteNames(string file)
    {
        var lines = new List<string>
        {
            "# Names of the scripts in the game with the build " +
                module.Mvid.ToString("D").Substring(0, 8).ToUpperInvariant()
        };
        lines.AddRange(notes.Select(note => "# " + note));
        lines.AddRange(
            types.Where(t => t.HasGenericParameters)
                .Select(t => t.Name)
                .Concat(methods.Where(m => m.HasGenericParameters)
                            .Select(m => m.Name))
                .Distinct()
                .Select(n => "# Generic, needs a test with every kind of " +
                             "type it is used with: " + Original(n)));
        lines.AddRange(table.Select(pair => pair.Key + "\t" + pair.Value));
        File.WriteAllLines(file, lines);
    }

    string Original(string name)
    {
        return table.TryGetValue(name, out string original) ? original : name;
    }
}

// Short names in no order, which the scripts do not use themselves.
class Names
{
    readonly HashSet<string> taken = new HashSet<string>();
    readonly Random random = new Random(NewSeed());
    int length = 3;

    static int NewSeed()
    {
        var bytes = new byte[4];
        using (RandomNumberGenerator source = RandomNumberGenerator.Create())
        {
            source.GetBytes(bytes);
        }
        return BitConverter.ToInt32(bytes, 0);
    }

    public void Reserve(string name)
    {
        taken.Add(name);
    }

    public string Next()
    {
        for (int attempt = 0;; attempt++)
        {
            if (attempt == 20)
            {
                attempt = 0;
                length++;
            }
            var name = new StringBuilder();
            for (int i = 0; i < length; i++)
            {
                name.Append((char)('a' + random.Next(26)));
            }
            if (taken.Add(name.ToString()))
            {
                return name.ToString();
            }
        }
    }
}

// Turns the texts of the scripts into calls that put them together from
// scrambled data the first time each is used.
class HiddenTexts
{
    // Same as in Make below.
    const uint Factor = 1664525;
    const uint Step = 1013904223;

    static readonly Dictionary<OpCode, OpCode> LongBranches =
        new Dictionary<OpCode, OpCode>
        {
            { OpCodes.Br_S, OpCodes.Br },
            { OpCodes.Brfalse_S, OpCodes.Brfalse },
            { OpCodes.Brtrue_S, OpCodes.Brtrue },
            { OpCodes.Beq_S, OpCodes.Beq },
            { OpCodes.Bge_S, OpCodes.Bge },
            { OpCodes.Bgt_S, OpCodes.Bgt },
            { OpCodes.Ble_S, OpCodes.Ble },
            { OpCodes.Blt_S, OpCodes.Blt },
            { OpCodes.Bne_Un_S, OpCodes.Bne_Un },
            { OpCodes.Bge_Un_S, OpCodes.Bge_Un },
            { OpCodes.Bgt_Un_S, OpCodes.Bgt_Un },
            { OpCodes.Ble_Un_S, OpCodes.Ble_Un },
            { OpCodes.Blt_Un_S, OpCodes.Blt_Un },
            { OpCodes.Leave_S, OpCodes.Leave },
        };

    readonly ModuleDefinition module;
    readonly TypeDefinition holder;
    readonly MethodDefinition get;
    readonly Dictionary<string, int> indices = new Dictionary<string, int>();
    readonly List<string> texts = new List<string>();

    public HiddenTexts(ModuleDefinition module)
    {
        this.module = module;
        TypeSystem system = module.TypeSystem;
        holder = new TypeDefinition(
            "", "Texts",
            TypeAttributes.NotPublic | TypeAttributes.Abstract |
                TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit,
            system.Object);
        get = new MethodDefinition(
            "Get", MethodAttributes.Assembly | MethodAttributes.Static,
            system.String);
        get.Parameters.Add(new ParameterDefinition(system.Int32));
    }

    public void Hide(MethodBody body)
    {
        List<Instruction> loads =
            body.Instructions
                .Where(i => i.OpCode == OpCodes.Ldstr &&
                            ((string)i.Operand).Length > 0)
                .ToList();
        if (loads.Count == 0)
        {
            return;
        }
        // The code gets longer than short branches may reach.
        foreach (Instruction instruction in body.Instructions)
        {
            if (LongBranches.TryGetValue(instruction.OpCode, out OpCode wide))
            {
                instruction.OpCode = wide;
            }
        }
        ILProcessor il = body.GetILProcessor();
        foreach (Instruction load in loads)
        {
            var text = (string)load.Operand;
            if (!indices.TryGetValue(text, out int index))
            {
                index = texts.Count;
                indices.Add(text, index);
                texts.Add(text);
            }
            load.OpCode = OpCodes.Ldc_I4;
            load.Operand = index;
            il.InsertAfter(load, il.Create(OpCodes.Call, get));
        }
    }

    // Adds the data and the code to read it, if there was anything to hide.
    public TypeDefinition Finish()
    {
        if (texts.Count == 0)
        {
            return null;
        }
        module.Types.Add(holder);
        TypeSystem system = module.TypeSystem;
        var data = new FieldDefinition(
            "data", FieldAttributes.Private | FieldAttributes.Static,
            new ArrayType(system.UInt16));
        var starts = new FieldDefinition(
            "starts", FieldAttributes.Private | FieldAttributes.Static,
            new ArrayType(system.Int32));
        var made = new FieldDefinition(
            "made", FieldAttributes.Private | FieldAttributes.Static,
            new ArrayType(system.String));
        holder.Fields.Add(data);
        holder.Fields.Add(starts);
        holder.Fields.Add(made);

        // The end of a text is the start of the next one.
        var start = new List<int> { 0 };
        var units = new List<ushort>();
        foreach (string text in texts)
        {
            uint key = FirstKey(start.Count - 1);
            foreach (char unit in text)
            {
                key = key * Factor + Step;
                units.Add((ushort)(unit ^ (key >> 16)));
            }
            start.Add(units.Count);
        }
        var unitBytes = new byte[units.Count * 2];
        Buffer.BlockCopy(units.ToArray(), 0, unitBytes, 0, unitBytes.Length);
        var startBytes = new byte[start.Count * 4];
        Buffer.BlockCopy(start.ToArray(), 0, startBytes, 0, startBytes.Length);

        MethodDefinition make = AddMake(data, starts, made);
        AddGet(made, make);

        var setup = new MethodDefinition(
            ".cctor",
            MethodAttributes.Private | MethodAttributes.Static |
                MethodAttributes.SpecialName |
                MethodAttributes.RTSpecialName | MethodAttributes.HideBySig,
            system.Void);
        holder.Methods.Add(setup);
        ILProcessor il = setup.Body.GetILProcessor();
        AddArray(il, data, units.Count, system.UInt16, unitBytes);
        AddArray(il, starts, start.Count, system.Int32, startBytes);
        il.Emit(OpCodes.Ldc_I4, texts.Count);
        il.Emit(OpCodes.Newarr, system.String);
        il.Emit(OpCodes.Stsfld, made);
        il.Emit(OpCodes.Ret);
        return holder;
    }

    static uint FirstKey(int index)
    {
        return (uint)index * Step + Factor;
    }

    // array = new T[count] with the bytes of a field, as compilers do it.
    void AddArray(ILProcessor il, FieldDefinition array, int count,
                  TypeReference element, byte[] bytes)
    {
        var block = new TypeDefinition(
            "", array.Name + "Block",
            TypeAttributes.NestedPrivate | TypeAttributes.ExplicitLayout |
                TypeAttributes.Sealed,
            module.ImportReference(ValueType()))
        {
            PackingSize = 1,
            ClassSize = bytes.Length
        };
        holder.NestedTypes.Add(block);
        var content = new FieldDefinition(
            array.Name + "Content",
            FieldAttributes.Private | FieldAttributes.Static |
                FieldAttributes.HasFieldRVA,
            block)
        {
            InitialValue = bytes
        };
        holder.Fields.Add(content);
        il.Emit(OpCodes.Ldc_I4, count);
        il.Emit(OpCodes.Newarr, element);
        il.Emit(OpCodes.Dup);
        il.Emit(OpCodes.Ldtoken, content);
        il.Emit(OpCodes.Call, InitializeArray());
        il.Emit(OpCodes.Stsfld, array);
    }

    TypeReference Core(string space, string name, bool isValueType = false)
    {
        return new TypeReference(space, name, module,
                                 module.TypeSystem.CoreLibrary, isValueType);
    }

    TypeReference ValueType()
    {
        return Core("System", "ValueType");
    }

    MethodReference InitializeArray()
    {
        var method = new MethodReference(
            "InitializeArray", module.TypeSystem.Void,
            Core("System.Runtime.CompilerServices", "RuntimeHelpers"));
        method.Parameters.Add(
            new ParameterDefinition(Core("System", "Array")));
        method.Parameters.Add(new ParameterDefinition(
            Core("System", "RuntimeFieldHandle", true)));
        return method;
    }

    // static string Get(int index) { return made[index] ?? Make(index); }
    void AddGet(FieldDefinition made, MethodDefinition make)
    {
        holder.Methods.Add(get);
        ILProcessor il = get.Body.GetILProcessor();
        Instruction end = il.Create(OpCodes.Ret);
        il.Emit(OpCodes.Ldsfld, made);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Ldelem_Ref);
        il.Emit(OpCodes.Dup);
        il.Emit(OpCodes.Brtrue, end);
        il.Emit(OpCodes.Pop);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Call, make);
        il.Append(end);
    }

    // static string Make(int index)
    // {
    //     var units = new char[starts[index + 1] - starts[index]];
    //     uint key = FirstKey(index);
    //     for (int i = 0; i < units.Length; i++)
    //     {
    //         key = key * Factor + Step;
    //         units[i] = (char)(data[starts[index] + i] ^ (key >> 16));
    //     }
    //     return made[index] = new string(units);
    // }
    MethodDefinition AddMake(FieldDefinition data, FieldDefinition starts,
                             FieldDefinition made)
    {
        TypeSystem system = module.TypeSystem;
        var make = new MethodDefinition(
            "Make", MethodAttributes.Private | MethodAttributes.Static,
            system.String);
        make.Parameters.Add(new ParameterDefinition(system.Int32));
        var units = new VariableDefinition(new ArrayType(system.Char));
        var key = new VariableDefinition(system.UInt32);
        var i = new VariableDefinition(system.Int32);
        var text = new VariableDefinition(system.String);
        foreach (VariableDefinition variable in new[] { units, key, i, text })
        {
            make.Body.Variables.Add(variable);
        }
        make.Body.InitLocals = true;
        holder.Methods.Add(make);

        ILProcessor il = make.Body.GetILProcessor();
        il.Emit(OpCodes.Ldsfld, starts);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Ldc_I4_1);
        il.Emit(OpCodes.Add);
        il.Emit(OpCodes.Ldelem_I4);
        il.Emit(OpCodes.Ldsfld, starts);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Ldelem_I4);
        il.Emit(OpCodes.Sub);
        il.Emit(OpCodes.Newarr, system.Char);
        il.Emit(OpCodes.Stloc, units);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Ldc_I4, unchecked((int)Step));
        il.Emit(OpCodes.Mul);
        il.Emit(OpCodes.Ldc_I4, unchecked((int)Factor));
        il.Emit(OpCodes.Add);
        il.Emit(OpCodes.Stloc, key);

        Instruction check = il.Create(OpCodes.Ldloc, i);
        Instruction loop = il.Create(OpCodes.Ldloc, key);
        il.Emit(OpCodes.Br, check);
        il.Append(loop);
        il.Emit(OpCodes.Ldc_I4, unchecked((int)Factor));
        il.Emit(OpCodes.Mul);
        il.Emit(OpCodes.Ldc_I4, unchecked((int)Step));
        il.Emit(OpCodes.Add);
        il.Emit(OpCodes.Stloc, key);
        il.Emit(OpCodes.Ldloc, units);
        il.Emit(OpCodes.Ldloc, i);
        il.Emit(OpCodes.Ldsfld, data);
        il.Emit(OpCodes.Ldsfld, starts);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Ldelem_I4);
        il.Emit(OpCodes.Ldloc, i);
        il.Emit(OpCodes.Add);
        il.Emit(OpCodes.Ldelem_U2);
        il.Emit(OpCodes.Ldloc, key);
        il.Emit(OpCodes.Ldc_I4, 16);
        il.Emit(OpCodes.Shr_Un);
        il.Emit(OpCodes.Xor);
        il.Emit(OpCodes.Conv_U2);
        il.Emit(OpCodes.Stelem_I2);
        il.Emit(OpCodes.Ldloc, i);
        il.Emit(OpCodes.Ldc_I4_1);
        il.Emit(OpCodes.Add);
        il.Emit(OpCodes.Stloc, i);
        il.Append(check);
        il.Emit(OpCodes.Ldloc, units);
        il.Emit(OpCodes.Ldlen);
        il.Emit(OpCodes.Conv_I4);
        il.Emit(OpCodes.Blt, loop);

        var constructor = new MethodReference(".ctor", system.Void,
                                              system.String)
        {
            HasThis = true
        };
        constructor.Parameters.Add(
            new ParameterDefinition(new ArrayType(system.Char)));
        il.Emit(OpCodes.Ldloc, units);
        il.Emit(OpCodes.Newobj, constructor);
        il.Emit(OpCodes.Stloc, text);
        il.Emit(OpCodes.Ldsfld, made);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Ldloc, text);
        il.Emit(OpCodes.Stelem_Ref);
        il.Emit(OpCodes.Ldloc, text);
        il.Emit(OpCodes.Ret);
        return make;
    }
}

// Empties the methods of an assembly inside its file. Writing it anew would
// number its parts differently than the machine code expects.
class CodeStripper
{
    const int MethodTable = 6;
    const ushort NoInlining = 8;

    readonly byte[] file;
    readonly int sections;
    readonly int sectionCount;

    CodeStripper(byte[] file)
    {
        this.file = file;
        int pe = I32(0x3c);
        sectionCount = U16(pe + 6);
        sections = pe + 24 + U16(pe + 20);
    }

    public static void Strip(string path)
    {
        var stripper = new CodeStripper(File.ReadAllBytes(path));
        stripper.StripMethods();
        File.WriteAllBytes(path, stripper.file);
    }

    int I32(int at)
    {
        return BitConverter.ToInt32(file, at);
    }

    ushort U16(int at)
    {
        return BitConverter.ToUInt16(file, at);
    }

    void PutU16(int at, int value)
    {
        file[at] = (byte)value;
        file[at + 1] = (byte)(value >> 8);
    }

    // Where in the file something is that gets loaded to `address`.
    int Offset(int address)
    {
        for (int i = 0; i < sectionCount; i++)
        {
            int section = sections + 40 * i;
            int start = I32(section + 12);
            int size = Math.Max(I32(section + 8), I32(section + 16));
            if (address >= start && address < start + size)
            {
                return address - start + I32(section + 20);
            }
        }
        throw new Exception("The assembly has no section for " + address);
    }

    void StripMethods()
    {
        int optional = I32(0x3c) + 24;
        bool isWide = U16(optional) == 0x20b;
        int directories = optional + (isWide ? 112 : 96);
        int cli = Offset(I32(directories + 14 * 8));
        int metadata = Offset(I32(cli + 8));
        int tables = TablesStream(metadata);

        // Which tables there are and how many rows they have, ECMA-335 II.24.2.6
        int heapSizes = file[tables + 6];
        ulong present = BitConverter.ToUInt64(file, tables + 8);
        var rows = new int[64];
        int at = tables + 24;
        for (int i = 0; i < 64; i++)
        {
            if ((present >> i & 1) != 0)
            {
                rows[i] = I32(at);
                at += 4;
            }
        }
        int text = (heapSizes & 1) != 0 ? 4 : 2;
        int guid = (heapSizes & 2) != 0 ? 4 : 2;
        int blob = (heapSizes & 4) != 0 ? 4 : 2;
        Func<int, int> index = table => rows[table] > 0xffff ? 4 : 2;
        // An index into one of several tables, which takes some of its bits.
        Func<int, int[], int> coded = (bits, options) =>
            options.Max(table => rows[table]) >= 1 << (16 - bits) ? 4 : 2;
        int typeDefOrRef = coded(2, new[] { 2, 1, 0x1b });
        int scope = coded(2, new[] { 0, 0x1a, 0x23, 1 });
        // The tables in front of the methods
        at += rows[0] * (2 + text + 3 * guid);
        at += rows[1] * (scope + 2 * text);
        at += rows[2] * (4 + 2 * text + typeDefOrRef + index(4) + index(6));
        at += rows[3] * index(4);
        at += rows[4] * (2 + text + blob);
        at += rows[5] * index(6);

        int row = 4 + 2 + 2 + text + blob + index(8);
        for (int i = 0; i < rows[MethodTable]; i++, at += row)
        {
            int address = I32(at);
            if (address != 0)
            {
                StripBody(Offset(address));
                // Or framework code compiled while the game runs would take
                // the empty body over instead of calling the machine code.
                PutU16(at + 4, U16(at + 4) | NoInlining);
            }
        }
    }

    int TablesStream(int metadata)
    {
        int at = metadata + 16 + I32(metadata + 12);
        int count = U16(at + 2);
        at += 4;
        for (int i = 0; i < count; i++)
        {
            int name = at + 8;
            int length = Array.IndexOf<byte>(file, 0, name) - name;
            if (Encoding.ASCII.GetString(file, name, length) == "#~")
            {
                return metadata + I32(at);
            }
            at = name + (length / 4 + 1) * 4;
        }
        throw new Exception("The assembly has no tables");
    }

    // ECMA-335 II.25.4
    void StripBody(int at)
    {
        const byte Return = 0x2a;
        bool isTiny = (file[at] & 3) == 2;
        if (isTiny)
        {
            Clear(at + 1, file[at] >> 2);
            file[at + 1] = Return;
            return;
        }
        int flags = U16(at);
        int code = at + 12;
        int size = I32(at + 4);
        int end = code + size;
        bool hasSections = (flags & 8) != 0;
        while (hasSections)
        {
            end = (end + 3) & ~3;
            int kind = file[end];
            bool isFat = (kind & 0x40) != 0;
            int length = isFat ? I32(end) >> 8 & 0xffffff : file[end + 1];
            hasSections = (kind & 0x80) != 0;
            end += length;
        }
        Clear(code, end - code);
        file[code] = Return;
        PutU16(at, flags & ~8);
        // The types of the local variables
        Clear(at + 8, 4);
    }

    void Clear(int at, int size)
    {
        Array.Clear(file, at, size);
    }
}
